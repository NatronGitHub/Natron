#!/bin/bash
# Unit test of changed_files.sh on a local git repository (no network): docs-only, C++, script,
# CMake, workflow, Dependabot and Read the Docs configuration, submodule-pointer, kept tools/tart/provision.sh and docs tutorial script, rename and mixed changes; the
# fail-closed cases (an unknown commit, an empty diff, a bad usage); and that its IGNORED and KEPT
# patterns match the "paths:" list of ci.yml's push trigger. Run it after changing changed_files.sh
# or that list: .github/workflows/changed_files_test.sh
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
script=$here/changed_files.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

repo=$tmp/repo
git init -q "$repo"
g() { git -C "$repo" -c user.name=t -c user.email=t@t -c commit.gpgsign=false "$@"; }
mkdir -p "$repo/Engine" "$repo/Documentation/source"
echo a > "$repo/Engine/Node.cpp"
echo a > "$repo/Documentation/source/index.rst"
echo a > "$repo/README.md"
g add -A
g commit -q -m base
base=$(g rev-parse HEAD)

# change PATH...: a commit on top of base that adds or edits each PATH; prints its sha
change() {
    g checkout -q "$base"
    local p
    for p in "$@"; do
        mkdir -p "$repo/$(dirname "$p")"
        echo "$RANDOM" >> "$repo/$p"
    done
    g add -A
    g commit -q -m "change $*"
    g rev-parse HEAD
}

# check NAME BASE HEAD EXPECTED: EXPECTED is the script's two output lines, joined by a space
check() {
    local name=$1 out
    out=$(cd "$repo" && GITHUB_STEP_SUMMARY='' "$script" "$2" "$3" 2> "$tmp/err" | tr '\n' ' ')
    if [ "$out" = "$4 " ]; then
        echo "ok   $name"
    else
        echo "FAIL $name: got '$out', expected '$4'"
        cat "$tmp/err"
        failed=1
    fi
}

check "docs only" "$base" "$(change Documentation/source/index.rst README.md INSTALL_LINUX.md)" "build=false cxx=false"
check "skills and templates" "$base" "$(change skills/a/SKILL.md .github/ISSUE_TEMPLATE/bug.md .github/PULL_REQUEST_TEMPLATE.md)" "build=false cxx=true"
check "Dependabot and Read the Docs configurations" "$base" "$(change .github/dependabot.yml .readthedocs.yaml)" "build=false cxx=true"
check "tools/tart" "$base" "$(change tools/tart/README.md)" "build=false cxx=false"
check "tools/tart/provision.sh is kept" "$base" "$(change tools/tart/provision.sh)" "build=true cxx=false"
check "tools/tart/check-minos.sh is kept" "$base" "$(change tools/tart/check-minos.sh)" "build=true cxx=false"
check "the plug-in tutorials script is kept" "$base" "$(change Documentation/source/_ext/natron_plugin_tutorials.py)" "build=true cxx=false"
check "its unit test is kept" "$base" "$(change Documentation/source/_ext/test_natron_plugin_tutorials.py)" "build=true cxx=false"
check "the User Guide's tutorial helper is kept" "$base" "$(change Documentation/source/guide/tutorial_project.py)" "build=true cxx=false"
check "a tutorial generator is not" "$base" "$(change Documentation/source/guide/make_hsvtool-tutorial.py)" "build=false cxx=false"
check "another docs extension is not" "$base" "$(change Documentation/source/_ext/natron_katex.py)" "build=false cxx=false"
check "C++" "$base" "$(change Engine/Node.cpp)" "build=true cxx=true"
check "C++ and docs" "$base" "$(change Engine/Node.cpp Documentation/source/index.rst)" "build=true cxx=true"
check "script" "$base" "$(change tools/utils/a.py)" "build=true cxx=false"
check "CMake" "$base" "$(change cmake/Foo.cmake)" "build=true cxx=true"
check "non-ASCII C++ file name" "$base" "$(change Engine/café.cpp)" "build=true cxx=true"
check "quote in a C++ file name" "$base" "$(change 'Engine/a"b.cpp')" "build=true cxx=true"
check "newline in a C++ file name" "$base" "$(change $'Engine/a\nb.h')" "build=true cxx=true"
check "non-ASCII docs file name" "$base" "$(change Documentation/source/café.rst)" "build=false cxx=false"
check "upper-case extension" "$base" "$(change Gui/Foo.CPP)" "build=true cxx=true"
check "CMakeLists.txt" "$base" "$(change Tests/CMakeLists.txt)" "build=true cxx=true"
check "workflow" "$base" "$(change .github/workflows/ci.yml)" "build=true cxx=true"
check "CHANGELOG.md is built in" "$base" "$(change CHANGELOG.md)" "build=true cxx=false"
check "README.md below the root is built" "$base" "$(change libs/README.md)" "build=true cxx=false"
check "INSTALL_*.md below the root is built" "$base" "$(change tools/INSTALL_X.md)" "build=true cxx=false"

# a rename out of the ignored paths: both sides count (--no-renames)
g checkout -q "$base"
mkdir -p "$repo/tools/utils"
g mv Documentation/source/index.rst tools/utils/index.rst
g commit -q -m rename
check "rename out of Documentation" "$base" "$(g rev-parse HEAD)" "build=true cxx=false"

# a submodule pointer (gitlink) change
g checkout -q "$base"
sub1=$(g rev-parse HEAD)
g update-index --add --cacheinfo "160000,$sub1,libs/OpenFX"
g commit -q -m "submodule"
withsub=$(g rev-parse HEAD)
g update-index --cacheinfo "160000,$withsub,libs/OpenFX"
g commit -q -m "submodule bump"
check "submodule pointer" "$withsub" "$(g rev-parse HEAD)" "build=true cxx=true"

# fail closed
check "unknown commit" "$base" 0123456789abcdef0123456789abcdef01234567 "build=true cxx=true"
check "empty diff" "$base" "$base" "build=true cxx=true"
check "empty HEAD" "$base" "" "build=true cxx=true"
out=$(cd "$repo" && "$script" "$base" 2>/dev/null | tr '\n' ' ')
if [ "$out" = "build=true cxx=true " ]; then echo "ok   usage"; else echo "FAIL usage: got '$out'"; failed=1; fi
out=$(cd "$tmp" && "$script" "$base" "$base" 2>/dev/null | tr '\n' ' ')
if [ "$out" = "build=true cxx=true " ]; then echo "ok   not a git repository"; else echo "FAIL not a git repository: got '$out'"; failed=1; fi

# The script's patterns against the push trigger's "paths:" list of ci.yml: every "!" pattern is
# ignored and every positive pattern but '**' is built, on a sample path made from it (** -> a/b.txt,
# * -> x), and the script ignores no more top-level alternatives than ci.yml lists.
patterns=$(awk '/^  push:/ {p=1; next} /^  [a-z_]+:/ {p=0} p && /^ *paths:/ {q=1; next} p && q && /^ *- / {print} p && q && !/^ *- / && !/^ *#/ {q=0}' "$here/ci.yml" |
    sed -E "s/^ *- *'?//; s/'? *$//")
[ -n "$patterns" ] || { echo "FAIL no paths: list found in ci.yml's push trigger"; exit 1; }
ignored=0
while IFS= read -r pat; do
    [ "$pat" = '**' ] && continue
    neg=false
    case $pat in '!'*) neg=true; pat=${pat#!}; ignored=$((ignored + 1)) ;; esac
    sample=${pat//\*\*/a/b.txt}
    sample=${sample//\*/x}
    expected=$([ "$neg" = true ] && echo false || echo true)
    got=$(cd "$repo" && "$script" "$base" "$(change "$sample")" 2>/dev/null | sed -n 's/^build=//p')
    if [ "$got" = "$expected" ]; then
        echo "ok   ci.yml paths: $pat ($sample: build=$got)"
    else
        echo "FAIL ci.yml paths: $pat ($sample: build=$got, expected $expected)"
        failed=1
    fi
done <<< "$patterns"
alternatives=$(sed -n "s/^IGNORED='^(\(.*\))\$'$/\1/p" "$script" | tr '|' '\n' | wc -l | tr -d ' ')
if [ "$alternatives" = "$ignored" ]; then
    echo "ok   IGNORED has the $ignored patterns of ci.yml"
else
    echo "FAIL IGNORED has $alternatives alternatives, ci.yml's push trigger leaves out $ignored paths"
    failed=1
fi

exit $failed
