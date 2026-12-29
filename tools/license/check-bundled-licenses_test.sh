#!/bin/bash
# Unit test of check-bundled-licenses.sh, on made-up packages and licence lists, and on the real
# lists (bundled-libraries.txt, components/README.md and Gui/GuiResources.qrc must agree), and
# checks that components/LICENSE-Mesa.txt is the licence of the Mesa of the Linux SDK, the Windows
# osmesa package, the macOS SDK and the Windows WGL builds, and that
# components/LICENSE-ImageMagick-NOTICE.txt is the NOTICE of their ImageMagick and
# components/LICENSE-OpenImageIO-THIRD-PARTY.txt the THIRD-PARTY.md of their OpenImageIO. Run it after
# changing check-bundled-licenses.sh or the lists (BASH_UNDER_TEST=/bin/bash runs the script with
# another bash, e.g. macOS' bash 3.2).
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
script=$here/check-bundled-licenses.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

run() { "${BASH_UNDER_TEST:-bash}" "$script" "$@"; }

# check NAME EXPECTED_STATUS EXPECTED_OUTPUT_ERE [DIR...]: runs the script on DIR..., with the lists
# of $tmp/lists, and checks its exit status and that its output matches the ERE ("" for none)
check() {
    local name="$1" status="$2" re="$3" out s=0
    shift 3
    out=$(COMPONENTS_DIR="$tmp/lists/components" LIBRARIES_LIST="$tmp/lists/libraries.txt" \
              QRC="$tmp/lists/res.qrc" run "$@" 2>&1) || s=$?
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

# lists: two components, OpenSSL and NSS (whose libssl3 must not be taken for OpenSSL's libssl.3)
lists() {
    rm -rf "$tmp/lists"
    mkdir -p "$tmp/lists/components"
    cat > "$tmp/lists/components/README.md" <<'EOF'
* NSS (MPL 2.0) https://example.org/nss
* OpenSSL 3 (Apache 2.0) https://example.org/openssl
EOF
    echo MPL > "$tmp/lists/components/LICENSE-MPL-2.0.txt"
    echo Apache > "$tmp/lists/components/LICENSE-OpenSSL.txt"
    cat > "$tmp/lists/libraries.txt" <<'EOF'
# a comment, then a blank line

^(lib)?(nss3|ssl3)\.   ; NSS ; LICENSE-MPL-2.0.txt
^lib(ssl|crypto)[.-]   ; OpenSSL 3 ; LICENSE-OpenSSL.txt  # a comment
EOF
    {
        echo '<RCC><qresource prefix="/">'
        for f in LICENSE-MPL-2.0.txt LICENSE-OpenSSL.txt; do
            echo "<file alias=\"$f\">../tools/license/components/$f</file>"
        done
        echo '</qresource></RCC>'
    } > "$tmp/lists/res.qrc"
}

# pkg NAME FILE...: a package directory with these (empty) files and directories
pkg() {
    local d="$tmp/pkg/$1" f
    shift
    rm -rf "$d"
    mkdir -p "$d"
    for f in "$@"; do
        case "$f" in
            */) mkdir -p "$d/$f";;
            *) touch "$d/$f";;
        esac
    done
}

lists
pkg mac libssl.3.dylib libcrypto.3.dylib libssl3.dylib libnss3.dylib README.txt python3.11/
pkg linux libssl.so.3 libcrypto.so libnss3.so
pkg win libssl-4-x64.dll nss3.dll
check "the lists agree" 0 ""
check "every library has an entry" 0 "" "$tmp/pkg/mac" "$tmp/pkg/linux" "$tmp/pkg/win"

pkg mac libssl.3.dylib libfoo.1.dylib Foo.framework/ libbar.so.2 bar.dll notalib.txt
check "libraries without an entry" 1 "pkg/mac/libfoo\.1\.dylib: no licence entry" "$tmp/pkg/mac"
check "a framework without an entry" 1 "pkg/mac/Foo\.framework: no licence entry" "$tmp/pkg/mac"
check "a .so.N without an entry" 1 "pkg/mac/libbar\.so\.2: no licence entry" "$tmp/pkg/mac"
check "a DLL without an entry" 1 "pkg/mac/bar\.dll: no licence entry" "$tmp/pkg/mac"
out=$(COMPONENTS_DIR="$tmp/lists/components" LIBRARIES_LIST="$tmp/lists/libraries.txt" \
          QRC="$tmp/lists/res.qrc" run "$tmp/pkg/mac" 2>&1 || true)
if echo "$out" | grep -q -E 'libssl\.3\.dylib|notalib'; then
    echo "FAIL the other files are not reported"; echo "$out"; failed=1
else
    echo "PASS the other files are not reported"
fi
check "not a directory" 1 "nodir is not a directory" "$tmp/pkg/nodir"
check "a glob that matched nothing is skipped" 0 "" "$tmp/pkg/win" "$tmp/pkg/"'*'".bundle/Libraries"

lists
sed -i.bak -e '/NSS/d' "$tmp/lists/components/README.md"
check "a component without a README line" 1 "component 'NSS' has no '\* NSS \(' line in README.md"

lists
rm "$tmp/lists/components/LICENSE-MPL-2.0.txt"
check "a missing licence file" 1 "LICENSE-MPL-2.0.txt \(of 'NSS'\) not found"

lists
echo other > "$tmp/lists/components/LICENSE-Other.txt"
check "a licence file not in the qrc" 1 "LICENSE-Other.txt is not in res.qrc"

lists
echo '^libz[.-]' >> "$tmp/lists/libraries.txt"
check "a line without a component" 1 "no component for '\^libz\[\.-\]"

# CRLF lists (a Windows checkout with core.autocrlf=true)
lists
for f in libraries.txt components/README.md; do
    sed -e $'s/$/\r/' "$tmp/lists/$f" > "$tmp/lists/$f.crlf" && mv "$tmp/lists/$f.crlf" "$tmp/lists/$f"
done
check "CRLF lists" 0 "" "$tmp/pkg/win"

# the real lists
s=0
out=$(run 2>&1) || s=$?
if [ "$s" = 0 ] && [ -z "$out" ]; then
    echo "PASS the real lists agree"
else
    echo "FAIL the real lists agree"; echo "$out"
    failed=1
fi

# LICENSE-Mesa.txt is the licence of the Mesa that Shadertoy links (the Linux SDK's, the Windows
# osmesa package's and the macOS SDK's, tools/tart/provision.sh) and the Windows WGL builds'
# (MESA_WGL_TAG of build-Windows-installer.sh): bump it with Mesa (docs/license.rst, licenses/ and
# the notices of the new version)
root=$(cd "$here/../.." && pwd)
mesa_lic=$(sed -n '1s/^Mesa \([0-9.]*\) .*/\1/p' "$here/components/LICENSE-Mesa.txt")
mesa_linux=$(sed -n 's/^OSMESA_VERSION=\([0-9.]*\).*/\1/p' "$root/tools/jenkins/include/scripts/pkg/osmesa.sh")
mesa_windows=$(sed -n 's/^_osmesa=\([0-9.]*\).*/\1/p' "$root/tools/MINGW-packages/mingw-w64-osmesa/PKGBUILD")
mesa_macos=$(sed -n 's/^osmesa_version=\([0-9.]*\).*/\1/p' "$root/tools/tart/provision.sh")
mesa_wgl=$(sed -n 's/^MESA_WGL_TAG=osmesa-mesa-\([0-9.]*\)-.*/\1/p' "$root/tools/jenkins/build-Windows-installer.sh")
if [ -n "$mesa_lic" ] && [ "$mesa_lic" = "$mesa_linux" ] && [ "$mesa_lic" = "$mesa_windows" ] &&
       [ "$mesa_lic" = "$mesa_macos" ] && [ "$mesa_lic" = "$mesa_wgl" ] &&
       grep -q -x 'docs/license.rst' "$here/components/LICENSE-Mesa.txt"; then
    echo "PASS LICENSE-Mesa.txt is the licence of Mesa $mesa_lic"
else
    echo "FAIL LICENSE-Mesa.txt: Mesa '$mesa_lic', the Linux SDK has '$mesa_linux', the Windows osmesa package '$mesa_windows', the macOS SDK '$mesa_macos', the Windows WGL builds '$mesa_wgl' (and the file must have Mesa's docs/license.rst)"
    failed=1
fi

# LICENSE-ImageMagick-NOTICE.txt is the NOTICE file of the ImageMagick that openfx-arena links (the
# Linux SDK's, the macOS SDK's port and the Windows package's), which the ImageMagick License
# requires with it: bump it, and LICENSE-ImageMagick.txt (the LICENSE file), with ImageMagick
im_notice=$(sed -n '1s/^ImageMagick \([0-9.]*-[0-9]*\) .*/\1/p' "$here/components/LICENSE-ImageMagick-NOTICE.txt")
im_linux=$(sed -n 's/^MAGICK7_VERSION=\([0-9.]*-[0-9]*\).*/\1/p' "$root/tools/jenkins/include/scripts/pkg/imagemagick7.sh")
im_macos=$(sed -n 's/^github.setup  *ImageMagick ImageMagick \([0-9.]*-[0-9]*\).*/\1/p' "$root/tools/MacPorts/graphics/ImageMagick7/Portfile")
im_windows=$(sed -n 's/^_basever=\([0-9.]*-[0-9]*\).*/\1/p' "$root/tools/MINGW-packages/mingw-w64-imagemagick/PKGBUILD")
if [ -n "$im_notice" ] && [ "$im_notice" = "$im_linux" ] && [ "$im_notice" = "$im_macos" ] &&
       [ "$im_notice" = "$im_windows" ]; then
    echo "PASS LICENSE-ImageMagick-NOTICE.txt is the NOTICE of ImageMagick $im_notice"
else
    echo "FAIL LICENSE-ImageMagick-NOTICE.txt: ImageMagick '$im_notice', the Linux SDK has '$im_linux', the macOS SDK '$im_macos', the Windows package '$im_windows'"
    failed=1
fi

# LICENSE-OpenImageIO-THIRD-PARTY.txt is the THIRD-PARTY.md of the OpenImageIO that openfx-io links
# (the Linux SDK's, the macOS SDK's port, its first github.setup, and the Windows package's): bump
# it, and LICENSE-OpenImageIO.txt (its LICENSE.md), with OpenImageIO
oiio_lic=$(sed -n '1s/^OpenImageIO \([0-9.]*\) .*/\1/p' "$here/components/LICENSE-OpenImageIO-THIRD-PARTY.txt")
oiio_linux=$(sed -n 's/^OIIO_VERSION=\([0-9.]*\).*/\1/p' "$root/tools/jenkins/include/scripts/pkg/openimageio.sh")
oiio_macos=$(sed -n 's/^ *github.setup  *AcademySoftwareFoundation OpenImageIO \([0-9.]*\) .*/\1/p' "$root/tools/MacPorts/graphics/openimageio/Portfile" | head -1)
oiio_windows=$(sed -n 's/^pkgver=\([0-9.]*\).*/\1/p' "$root/tools/MINGW-packages/mingw-w64-openimageio/PKGBUILD")
if [ -n "$oiio_lic" ] && [ "$oiio_lic" = "$oiio_linux" ] && [ "$oiio_lic" = "$oiio_macos" ] &&
       [ "$oiio_lic" = "$oiio_windows" ]; then
    echo "PASS LICENSE-OpenImageIO-THIRD-PARTY.txt is the THIRD-PARTY.md of OpenImageIO $oiio_lic"
else
    echo "FAIL LICENSE-OpenImageIO-THIRD-PARTY.txt: OpenImageIO '$oiio_lic', the Linux SDK has '$oiio_linux', the macOS SDK '$oiio_macos', the Windows package '$oiio_windows'"
    failed=1
fi

exit "$failed"
