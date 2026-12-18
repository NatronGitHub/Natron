#!/bin/bash
# Unit test of install_natron_pacman_repo.sh without MSYS2 or the network: wget serves the files of
# a made-up release tree, and natron_repo_common.sh and cygpath are stubs. It checks that the
# package repository zip is used only when it matches its .sha256 (#2168). Run it after changing
# install_natron_pacman_repo.sh: .github/workflows/install_natron_pacman_repo_test.sh
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/install_natron_pacman_repo.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0
version=20261210-1
zip=natron_package_repo-$version.zip
release=releases/download/windows-mingw-package-repo

# the stubs: wget -O FILE URL copies $tmp/serve/<host>/<path> of the URL, or fails (wget's exit
# status 8, a server error, for a missing file)
mkdir -p "$tmp/bin" "$tmp/natron/tools/MINGW-packages"
cat > "$tmp/bin/wget" <<'EOF'
#!/bin/bash
out= url=
while [ $# -gt 0 ]; do
    case "$1" in
        -O) out="$2"; shift ;;
        -*) ;;
        *) url="$1" ;;
    esac
    shift
done
src="$WGET_SERVE/${url#https://}"
: > "$out"
[ -f "$src" ] && cp "$src" "$out" || exit 8
EOF
printf '#!/bin/bash\necho "$2"\n' > "$tmp/bin/cygpath"
chmod +x "$tmp/bin/wget" "$tmp/bin/cygpath"
echo "$version" > "$tmp/natron/tools/MINGW-packages/windows_pacman_repo_version.txt"
cat > "$tmp/natron/tools/MINGW-packages/natron_repo_common.sh" <<'EOF'
natron_repo_init() { echo "natron_repo_init $1"; }
natron_repo_install_overrides() { :; }
EOF

# a valid package repository zip, a corrupt copy of it, another valid zip and their checksums
mkdir -p "$tmp/zip"
echo db > "$tmp/zip/natron.db.tar.gz"
(cd "$tmp/zip" && zip -q good.zip natron.db.tar.gz)
echo other > "$tmp/zip/natron.db.tar.gz"
(cd "$tmp/zip" && zip -q other.zip natron.db.tar.gz)
cp "$tmp/zip/good.zip" "$tmp/zip/bad.zip"
printf 'x' | dd of="$tmp/zip/bad.zip" bs=1 seek=40 conv=notrunc 2> /dev/null
sha() { sha256sum "$1" | awk '{ print $1 }'; }

# serve OWNER/REPO ZIP|- SHA256|-: publish ZIP and a .sha256 with SHA256 on OWNER/REPO's release
serve() {
    local d="$tmp/serve/github.com/$1/$release"
    mkdir -p "$d"
    [ "$2" = - ] || cp "$tmp/zip/$2" "$d/$zip"
    [ "$3" = - ] || echo "$3  $zip" > "$d/$zip.sha256"
}

# check NAME EXPECTED_STATUS EXPECTED_OUTPUT_ERE: runs the script from the fork me/Natron, in a
# new repository directory, and checks its exit status, its output and that the zip was unpacked
# (status 0) or not
check() {
    local name="$1" status="$2" re="$3" out s=0
    # (an existing directory: macOS' realpath, unlike GNU's, needs one)
    rm -rf "${tmp:?}/repo" "${tmp:?}/$zip"
    mkdir "$tmp/repo"
    out=$(cd "$tmp" && PATH="$tmp/bin:$PATH" WGET_SERVE="$tmp/serve" MSYSTEM=UCRT64 \
              GITHUB_REPOSITORY=me/Natron NATRON_REPO_NO_LOCAL_BUILD=1 \
              bash "$script" "$tmp/natron" "$tmp/repo" 2>&1) || s=$?
    if [ "$s" != "$status" ]; then
        echo "FAIL $name: exit status $s, expected $status"; echo "$out"
        failed=1
    elif ! echo "$out" | grep -q -E "$re"; then
        echo "FAIL $name: no output matching '$re'"; echo "$out"
        failed=1
    elif [ "$status" = 0 ] && [ ! -f "$tmp/repo/natron.db.tar.gz" ]; then
        echo "FAIL $name: the zip was not unpacked"; echo "$out"
        failed=1
    elif [ -e "$tmp/repo/$zip.sha256" ]; then
        echo "FAIL $name: $zip.sha256 left behind"; echo "$out"
        failed=1
    elif [ "$status" != 0 ] && [ -e "$tmp/repo/$zip" ]; then
        echo "FAIL $name: the rejected $zip left behind"; echo "$out"
        failed=1
    else
        echo "PASS $name"
    fi
}

rm -rf "$tmp/serve"; serve NatronGitHub/Natron good.zip "$(sha "$tmp/zip/good.zip")"
check "upstream zip with a matching .sha256" 0 "Fetched $zip from https://github.com/NatronGitHub/Natron \(sha256 checked\)"

rm -rf "$tmp/serve"; serve NatronGitHub/Natron good.zip "$(sha "$tmp/zip/good.zip" | tr a-f A-F)"
check "an upper-case .sha256" 0 "Fetched $zip from https://github.com/NatronGitHub/Natron"

rm -rf "$tmp/serve"; serve NatronGitHub/Natron good.zip -
printf '%s\r\n' "$(sha "$tmp/zip/good.zip")" > "$tmp/serve/github.com/NatronGitHub/Natron/$release/$zip.sha256"
check "a .sha256 with only the checksum and a CRLF line end" 0 "Fetched $zip from https://github.com/NatronGitHub/Natron \(sha256 checked\)"

rm -rf "$tmp/serve"; serve NatronGitHub/Natron bad.zip "$(sha "$tmp/zip/good.zip")"
check "a corrupt zip" 1 "$zip: sha256 [0-9a-f]{64}, expected $(sha "$tmp/zip/good.zip")"

rm -rf "$tmp/serve"; serve NatronGitHub/Natron other.zip "$(sha "$tmp/zip/good.zip")"
check "a valid zip that is not the one of the .sha256" 1 "$zip: sha256 $(sha "$tmp/zip/other.zip"), expected"

rm -rf "$tmp/serve"; serve NatronGitHub/Natron good.zip -
check "a zip without its .sha256" 1 "no $zip with a matching .sha256 on the windows-mingw-package-repo release"

rm -rf "$tmp/serve"; serve NatronGitHub/Natron good.zip "not a checksum"
check "a .sha256 without a checksum" 1 "$zip.sha256 has no sha256"

rm -rf "$tmp/serve"
serve me/Natron bad.zip "$(sha "$tmp/zip/good.zip")"
serve NatronGitHub/Natron good.zip "$(sha "$tmp/zip/good.zip")"
check "a corrupt fork zip, then upstream's" 0 "Fetched $zip from https://github.com/NatronGitHub/Natron"

rm -rf "$tmp/serve"
serve me/Natron good.zip "$(sha "$tmp/zip/good.zip")"
check "the fork's zip first" 0 "Fetched $zip from https://github.com/me/Natron"


# the overrides of each flavour (the real natron_repo_common.sh: definitions only)
overrides() {
    # shellcheck source=tools/MINGW-packages/natron_repo_common.sh
    (export SDK_FLAVOUR=$1; source "$(dirname "$script")/../../tools/MINGW-packages/natron_repo_common.sh"; natron_repo_overrides | paste -sd' ' -)
}
for t in "qt5|freetype qt5-base libultrahdr" "|freetype qt5-base libultrahdr" "qt6|freetype libultrahdr"; do
    f=${t%%|*} want=${t#*|}
    got=$(overrides "$f")
    if [ "$got" = "$want" ]; then
        echo "PASS the overrides of flavour ${f:-(default)}"
    else
        echo "FAIL the overrides of flavour ${f:-(default)}: $got, expected $want"; failed=1
    fi
done

exit "$failed"
