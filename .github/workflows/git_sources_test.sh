#!/bin/bash
# Unit test of tools/MINGW-packages/git_sources.sh, which build_natron_package_repo.sh uses to put
# in place a git source that makepkg could not clone, without MSYS2 or the network: makepkg
# --printsrcinfo and curl are stubs (curl serves the files of a made-up mirror tree), and the clones
# are made here with git. It checks the copies of makepkg's clones on the SDK source mirror
# (seed_git_sources_from_mirror: the list, the sha256, the clone's checks and the new config), MSYS2's
# source packages (seed_git_sources_from_msys2, with the signature check stubbed), and that
# git_sources_mirror.txt has the qt5-base clone of the commit that its PKGBUILD pins. Run it after
# changing git_sources.sh or git_sources_mirror.txt: .github/workflows/git_sources_test.sh
# (check evaluates its single-quoted condition: the variables and functions that only the
# conditions use look unused to shellcheck)
# shellcheck disable=SC2016,SC2034,SC2329
set -euo pipefail

top=$(cd "$(dirname "$0")/../.." && pwd)
lib=$top/tools/MINGW-packages/git_sources.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0
pass() { echo "PASS: $1"; }
fail() { echo "FAIL: $1"; failed=1; }
check() { if eval "$2"; then pass "$1"; else fail "$1"; fi; }

sha256() { if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | awk '{print $1}'; }

# the stubs: makepkg --printsrcinfo prints $SRCINFO; curl -o FILE URL copies $CURL_SERVE/<host>/<path>
# of the URL and logs it to $tmp/curl.log, or fails (curl -f's exit status 22)
mkdir -p "$tmp/bin"
cat > "$tmp/bin/makepkg" <<'EOF'
#!/bin/bash
[ "$1" = --printsrcinfo ] && cat "$SRCINFO"
EOF
cat > "$tmp/bin/curl" <<'EOF'
#!/bin/bash
out= url=
while [ $# -gt 0 ]; do
    case "$1" in
        -o) out="$2"; shift ;;
        --retry|--connect-timeout|--speed-limit|--speed-time) shift ;;
        -*) ;;
        *) url="$1" ;;
    esac
    shift
done
echo "$url" >> "$CURL_LOG"
src="$CURL_SERVE/${url#https://}"
[ -f "$src" ] && cp "$src" "$out" || exit 22
EOF
if ! command -v sha256sum > /dev/null; then
    printf '#!/bin/bash\nshasum -a 256 "$@"\n' > "$tmp/bin/sha256sum"
fi
chmod +x "$tmp/bin"/*
export PATH="$tmp/bin:$PATH" CURL_SERVE="$tmp/serve" CURL_LOG="$tmp/curl.log" SRCINFO="$tmp/SRCINFO"
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1
g() { git -c user.name=t -c user.email=t@t -c init.defaultBranch=main "$@"; }

# an upstream repository with three commits and a release tag on the first, and a shallow bare
# clone of the third with the history since the tag and the tag, as the mirror's copy of makepkg's
# clone is made (README.md, "A git source on the SDK source mirror"): qt5-base's pkgver() counts
# the commits since its release tag
g init -q "$tmp/up"
echo zero > "$tmp/up/a.txt"; g -C "$tmp/up" add a.txt; g -C "$tmp/up" commit -qm zero
g -C "$tmp/up" tag -a -m release v1
echo one > "$tmp/up/a.txt"; g -C "$tmp/up" commit -qam one
old=$(g -C "$tmp/up" rev-parse HEAD)
echo two > "$tmp/up/a.txt"; g -C "$tmp/up" commit -qam two
commit=$(g -C "$tmp/up" rev-parse HEAD)
make_clone() { # make_clone DIR COMMIT: DIR, a shallow bare clone of COMMIT since v1, v1, a ref to COMMIT
    g init -q --bare "$1"
    g -C "$1" fetch -q --no-tags --shallow-exclude=refs/tags/v1 "file://$tmp/up" "$2"
    g -C "$1" fetch -q --no-tags --depth 1 "file://$tmp/up" refs/tags/v1:refs/tags/v1
    g -C "$1" update-ref refs/heads/main "$2"
    rm -f "$1/FETCH_HEAD"
}
make_tar() { # make_tar CLONE OUT: OUT, the .git.tar.xz of CLONE (named qtbase/ inside)
    mkdir -p "$tmp/pack"
    rm -rf "$tmp/pack/qtbase"; cp -R "$1" "$tmp/pack/qtbase"
    (cd "$tmp/pack" && tar -cf - qtbase) | xz -c > "$2"
}
make_clone "$tmp/clone" "$commit"
# a hook and a config option that git would run: the config and hooks must not survive
printf '#!/bin/sh\ntouch "%s/hook-ran"\n' "$tmp" > "$tmp/clone/hooks/post-checkout"
chmod +x "$tmp/clone/hooks/post-checkout"
g -C "$tmp/clone" config core.fsmonitor "touch $tmp/fsmonitor-ran"
mirror=$tmp/serve/mirror.example/Sources
file=MSYS2-natron/mingw-w64-qt5-base/qtbase-$commit.git.tar.xz
mkdir -p "$mirror/MSYS2-natron/mingw-w64-qt5-base"
make_tar "$tmp/clone" "$mirror/$file"
sha=$(sha256 "$mirror/$file")
export NATRON_GIT_SOURCES_MIRROR=https://mirror.example/Sources NATRON_GIT_SOURCES_LIST="$tmp/list.txt"
url="https://invent.example/qt/qt/qtbase"
srcinfo() { # srcinfo PKGREL SOURCE...
    { printf 'pkgbase = mingw-w64-qt5-base\n\tpkgver = 5.15.19+kde+r97\n\tpkgrel = %s\n' "$1"; shift
      for s in "$@"; do printf '\tsource = %s\n' "$s"; done
      printf '\npkgname = mingw-w64-clang-aarch64-qt5-base\n'; } > "$SRCINFO"
}
printf '# comment\nmingw-w64-qt5-base qtbase %s %s\n' "$commit" "$sha" > "$tmp/list.txt"

# shellcheck source=/dev/null
source "$lib"
run() { # run FUNCTION: FUNCTION in a fresh SRCDEST, in the package directory; its status in $status
    rm -rf "$tmp/srcdest" "$tmp/out.txt"; : > "$CURL_LOG"
    mkdir -p "$tmp/srcdest" "$tmp/pkg"
    status=0
    (cd "$tmp/pkg" && SRCDEST="$tmp/srcdest" "$1") > "$tmp/out.txt" 2>&1 || status=$?
}

# git_source_clone_name: makepkg's clone name and the URL
git_source_clone_name "git+https://h/x/qtbase.git#commit=abc"
check "clone name: the URL's last component without .git" '[ "$GIT_SOURCE_NAME" = qtbase ] && [ "$GIT_SOURCE_URL" = "https://h/x/qtbase.git#commit=abc" ]'
git_source_clone_name "other::git+https://h/x/qtbase#commit=abc"
check "clone name: name:: first" '[ "$GIT_SOURCE_NAME" = other ]'
check "clone name: not a git source" '! git_source_clone_name "https://h/x/qtbase.tar.xz"'

# the mirror: the listed clone is put in place, a plain clone with only its origin
srcinfo 1 "git+$url#commit=$commit" "0001-a.patch"
run seed_git_sources_from_mirror
cat "$tmp/out.txt"
check "mirror: succeeds" '[ "$status" = 0 ]'
check "mirror: downloads the listed file" 'grep -qxF "https://mirror.example/Sources/$file" "$CURL_LOG"'
check "mirror: the clone is in SRCDEST" '[ -f "$tmp/srcdest/qtbase/HEAD" ] && [ -f "$tmp/srcdest/qtbase/shallow" ]'
check "mirror: its origin is the PKGBUILD's URL" '[ "$(git -C "$tmp/srcdest/qtbase" config --get remote.origin.url)" = "$url" ]'
check "mirror: no hooks, no other config" '[ ! -e "$tmp/srcdest/qtbase/hooks" ] && ! git -C "$tmp/srcdest/qtbase" config --get core.fsmonitor > /dev/null'
check "mirror: a warning names the mirror's file" 'grep -q "^::warning::Took the git clone qtbase from the SDK source mirror.s $file" "$tmp/out.txt"'
# what makepkg then does (libmakepkg/source/git.sh): git archive of the commit (its sha256 check),
# a shared clone and a checkout of the commit
check "mirror: git archive of the pinned commit is upstream's" \
    '[ "$(git -C "$tmp/srcdest/qtbase" archive --format tar "$commit" | cksum)" = "$(git -C "$tmp/up" archive --format tar "$commit" | cksum)" ]'
(cd "$tmp/pkg" && rm -rf work && mkdir work && cd work &&
    git clone -q --origin=origin -s "$tmp/srcdest/qtbase" qtbase 2> /dev/null &&
    git -C qtbase checkout -q --force --no-track -B makepkg "$commit" --) && cloned=1 || cloned=0
check "mirror: makepkg's working copy has the commit's tree" '[ "$cloned" = 1 ] && [ "$(cat "$tmp/pkg/work/qtbase/a.txt")" = two ]'
check "mirror: makepkg's working copy counts the commits since the tag (pkgver)" \
    '[ "$cloned" = 1 ] && [ "$(git -C "$tmp/pkg/work/qtbase" rev-list --count "v1..$commit" 2> /dev/null)" = 2 ]'
check "mirror: no hook or fsmonitor ran" '[ ! -e "$tmp/hook-ran" ] && [ ! -e "$tmp/fsmonitor-ran" ]'

# a clone that makepkg has already: left alone, nothing downloaded
run_existing() { mkdir -p "$SRCDEST/qtbase"; echo keep > "$SRCDEST/qtbase/HEAD"; seed_git_sources_from_mirror; }
run run_existing
check "mirror: an existing clone stays" '[ "$status" = 0 ] && [ "$(cat "$tmp/srcdest/qtbase/HEAD")" = keep ] && [ ! -s "$CURL_LOG" ]'
# an empty clone directory counts as none
run_empty() { mkdir -p "$SRCDEST/qtbase"; seed_git_sources_from_mirror; }
run run_empty
check "mirror: an empty clone directory is replaced" '[ "$status" = 0 ] && [ -f "$tmp/srcdest/qtbase/HEAD" ]'

# a git source that the list doesn't name, or another commit of it: left to makepkg
srcinfo 1 "git+$url#commit=$old"
run seed_git_sources_from_mirror
check "mirror: another commit is not taken" '[ "$status" = 0 ] && [ ! -e "$tmp/srcdest/qtbase" ] && [ ! -s "$CURL_LOG" ]'
srcinfo 1 "git+https://invent.example/qt/qt/qttools#commit=$commit"
run seed_git_sources_from_mirror
check "mirror: an unlisted clone is not taken" '[ "$status" = 0 ] && [ ! -e "$tmp/srcdest/qttools" ] && [ ! -s "$CURL_LOG" ]'
srcinfo 1 "git+$url"
run seed_git_sources_from_mirror
check "mirror: a source without a pinned commit is not taken" '[ "$status" = 0 ] && [ ! -s "$CURL_LOG" ]'

# a file whose sha256 isn't the list's, a missing file: not used, an error
srcinfo 1 "git+$url#commit=$commit"
printf 'mingw-w64-qt5-base qtbase %s %064d\n' "$commit" 0 > "$tmp/list.txt"
run seed_git_sources_from_mirror
check "mirror: a wrong sha256 fails" '[ "$status" != 0 ] && [ ! -e "$tmp/srcdest/qtbase" ] && grep -q "not the sha256" "$tmp/out.txt"'
mv "$mirror/$file" "$tmp/moved.tar.xz"
printf 'mingw-w64-qt5-base qtbase %s %s\n' "$commit" "$sha" > "$tmp/list.txt"
run seed_git_sources_from_mirror
check "mirror: a missing file fails" '[ "$status" != 0 ] && [ ! -e "$tmp/srcdest/qtbase" ]'
mv "$tmp/moved.tar.xz" "$mirror/$file"

# clones that seed_git_clone refuses: without the pinned commit, with a symlink, not a bare clone
bad() { # bad NAME MAKE...: a listed mirror file made by MAKE in $tmp/bad (a copy of the clone) is refused
    local name=$1; shift
    rm -rf "$tmp/bad"; cp -R "$tmp/clone" "$tmp/bad"; "$@"
    make_tar "$tmp/bad" "$mirror/$file"
    printf 'mingw-w64-qt5-base qtbase %s %s\n' "$commit" "$(sha256 "$mirror/$file")" > "$tmp/list.txt"
    run seed_git_sources_from_mirror
    check "mirror: refused: $name" '[ "$status" != 0 ] && [ ! -e "$tmp/srcdest/qtbase" ]'
}
lacks() { rm -rf "$tmp/bad"; g init -q --bare "$tmp/bad"; g -C "$tmp/bad" fetch -q --depth 1 "file://$tmp/up" "$old"; }
bad "a clone without the pinned commit" lacks
bad "a clone with a symlink" ln -s /etc "$tmp/bad/refs/link"
# a commondir that points at another clone, in a clone that has the pinned commit: refused for
# the commondir itself
bad "a clone with a commondir" sh -c "echo '$tmp/clone' > '$tmp/bad/commondir'"
check "mirror: the commondir is what is refused" 'grep -q "has a .git, a commondir or a symlink" "$tmp/out.txt"'
bad "not a clone" rm -rf "$tmp/bad/objects"
make_tar "$tmp/clone" "$mirror/$file"
printf 'mingw-w64-qt5-base qtbase %s %s\n' "$commit" "$sha" > "$tmp/list.txt"

# MSYS2's source package: only for a decimal pkgrel (a package at MSYS2's version), signature checked
srcinfo 1 "git+$url#commit=$commit"
run seed_git_sources_from_msys2
check "msys2: not for a pkgrel without a decimal part" '[ "$status" = 0 ] && [ ! -e "$tmp/srcdest/qtbase" ] && [ ! -s "$CURL_LOG" ]'
if command -v zstd > /dev/null; then
    srcpkg=mingw-w64-qt5-base-5.15.19+kde+r97-4.src.tar.zst
    mkdir -p "$tmp/serve/repo.msys2.org/mingw/sources" "$tmp/spkg/mingw-w64-qt5-base"
    cp -R "$tmp/clone" "$tmp/spkg/mingw-w64-qt5-base/qtbase"
    (cd "$tmp/spkg" && tar -cf - mingw-w64-qt5-base) | zstd -qc > "$tmp/serve/repo.msys2.org/mingw/sources/$srcpkg"
    echo sig > "$tmp/serve/repo.msys2.org/mingw/sources/$srcpkg.sig"
    srcinfo 4.1 "git+$url#commit=$commit"
    msys2_verify_sig() { [ "$(cat "$1")" = sig ]; }
    run seed_git_sources_from_msys2
    cat "$tmp/out.txt"
    check "msys2: a signed source package's clone is taken" '[ "$status" = 0 ] && [ -f "$tmp/srcdest/qtbase/HEAD" ] && [ "$(git -C "$tmp/srcdest/qtbase" config --get remote.origin.url)" = "$url" ] && [ ! -e "$tmp/srcdest/qtbase/hooks" ]'
    check "msys2: from MSYS2's file name of the version" 'grep -qxF "https://repo.msys2.org/mingw/sources/$srcpkg" "$CURL_LOG"'
    msys2_verify_sig() { return 1; }
    run seed_git_sources_from_msys2
    check "msys2: a bad signature fails" '[ "$status" != 0 ] && [ ! -e "$tmp/srcdest/qtbase" ]'
else
    fail "msys2: zstd is needed for the MSYS2 source package cases"
fi

# the real list: the qt5-base clone of the commit that its PKGBUILD pins, the qt5-base source that
# invent.kde.org refuses to GitHub's runners
pkgbuild=$top/tools/MINGW-packages/mingw-w64-qt5-base/PKGBUILD
pinned=$(sed -n -E 's/^_commit=([0-9a-f]{40})$/\1/p' "$pkgbuild")
check "git_sources_mirror.txt: the qt5-base PKGBUILD's commit" \
    'awk -v c="$pinned" '"'"'$1 == "mingw-w64-qt5-base" && $2 == "qtbase" && $3 == c && $4 ~ /^[0-9a-f]{64}$/ {f = 1} END {exit !f}'"'"' "$top/tools/MINGW-packages/git_sources_mirror.txt"'
check "git_sources_mirror.txt: every line has a package directory, a commit and a sha256" \
    '! awk -v d="$top/tools/MINGW-packages" '"'"'$1 !~ /^#/ && NF { if (NF != 4 || $3 !~ /^[0-9a-f]{40}$/ || $4 !~ /^[0-9a-f]{64}$/ || system("test -f " d "/" $1 "/PKGBUILD")) print }'"'"' "$top/tools/MINGW-packages/git_sources_mirror.txt" | grep -q .'
check "build_natron_package_repo.sh: sources git_sources.sh and tries both" \
    'grep -q "^source \"\${BUILD_SCRIPT_DIR}/git_sources.sh\"" "$top/tools/MINGW-packages/build_natron_package_repo.sh" && grep -q "^ *seed_git_sources_from_msys2 ||" "$top/tools/MINGW-packages/build_natron_package_repo.sh" && grep -q "^ *seed_git_sources_from_mirror ||" "$top/tools/MINGW-packages/build_natron_package_repo.sh"'

if [ "$failed" = 0 ]; then echo "all passed"; else echo "FAILED"; fi
exit "$failed"
