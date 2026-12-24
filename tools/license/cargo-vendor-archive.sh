#!/bin/bash
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

# The Rust crates of a source tarball, as one archive for the SDK source mirror
# (sdk-source-mirror.rst, "Archives that Natron makes"). librsvg's release tarballs don't contain
# the crates that Cargo.lock names, and cargo would download them from crates.io during the
# build. The SDKs build instead with this archive, offline (source replacement:
# write_cargo_config below, and the same lines in the MacPorts and MSYS2 builds), so that the
# crates compiled into the library are part of the SDKs' and the packages' corresponding source.
#
#   cargo-vendor-archive.sh create [-u 'SPEC VERSION']... -o OUTDIR SOURCE_TARBALL
#       Writes OUTDIR/<top>-vendor.tar.xz, where <top> is the tarball's top directory
#       (librsvg-2.63.5): <top>-vendor/vendor/<crate>-<version>/, the output of
#       `cargo vendor --locked --versioned-dirs` for the tarball's Cargo.lock, and for each -u
#       for the Cargo.lock that `cargo update -p SPEC --precise VERSION` makes of it (MSYS2's
#       PKGBUILD changes Cargo.lock so: -u 'windows-sys@0.61.2 0.60.2'), that Cargo.lock as
#       <top>-vendor/<lock_name SPEC VERSION> (a build copies it over the tarball's: cargo
#       can't make it offline), and <top>-vendor/README.txt. Then checks it (below) and prints
#       its sha256. Needs cargo and crates.io. The archive is reproducible: GNU tar with sorted
#       names, no times or owners, and xz -9 on one thread give the same file for the same
#       crates, with the same cargo, tar and xz (run it in the Linux SDK image that
#       tools/sdk-pins.txt pins; pkg/librsvg.sh records the versions). A second person makes it
#       again so and compares its sha256 with the pinned one before it is uploaded: that
#       comparison is what shows that its crates are crates.io's. A -u's update takes the newest
#       releases of the crates it adds, so once one of them has a newer release the sha256
#       differs: then vendor the archive's Cargo.lock files again and compare the trees (diff -r;
#       sdk-source-mirror.rst gives the commands).
#   cargo-vendor-archive.sh check [-u 'SPEC VERSION']... ARCHIVE SOURCE_TARBALL
#       Offline, with the archive as the only crate source: `cargo fetch --frozen` for the
#       tarball's Cargo.lock and for the archive's Cargo.lock of each -u. It shows that the
#       archive is complete and agrees with the Cargo.lock files: cargo fails if a crate is
#       missing, or if the checksum that the archive records for it (its .cargo-checksum.json)
#       isn't the one Cargo.lock records. (It can't show that the files are crates.io's: the
#       archive's maker writes .cargo-checksum.json.)
#   cargo-vendor-archive.sh licenses [-u 'SPEC VERSION']... -p PACKAGE [-F FEATURES] \
#           -t TARGETS ARCHIVE SOURCE_TARBALL
#       Offline too: prints the licence and the licence files of every crate that PACKAGE
#       depends on for the space-separated TARGETS (licence_texts below): the text of
#       components/LICENSE-librsvg-crates.txt.
#
# The builds (pkg/librsvg.sh, the MacPorts overlay's graphics/librsvg, MSYS2's mingw-w64-librsvg)
# extract the archive next to the source, write the cargo configuration of write_cargo_config into
# their own CARGO_HOME, and build with cargo's offline mode on.

set -euo pipefail

die() { echo "cargo-vendor-archive.sh: $*" >&2; exit 1; }

# lock_name SPEC VERSION: the archive's Cargo.lock after `cargo update -p SPEC --precise VERSION`
lock_name() { echo "Cargo.lock.update-$1-to-$2"; }

WORKDIRS=()
cleanup() { if [ ${#WORKDIRS[@]} -gt 0 ]; then rm -rf "${WORKDIRS[@]}"; fi; }
trap cleanup EXIT

# write_cargo_config CARGO_HOME VENDOR_DIR: crates.io replaced by VENDOR_DIR, network off
write_cargo_config() {
    mkdir -p "$1"
    cat > "$1/config.toml" <<EOF
[source.crates-io]
replace-with = "vendored-sources"

[source.vendored-sources]
directory = "$2"

[net]
offline = true
EOF
}

# gnu_tar: GNU tar (gtar on macOS)
gnu_tar() {
    local t
    for t in tar gtar; do
        if command -v "$t" > /dev/null && "$t" --version 2> /dev/null | grep -E '^tar \(GNU tar\)' > /dev/null; then
            echo "$t"
            return 0
        fi
    done
    die "GNU tar is needed (tar --sort=name)"
}

# top_dir TARBALL: the tarball's single top directory
top_dir() {
    local top
    top=$(tar -tf "$1" | sed 's|^\./||; s|/.*||' | sort -u)
    [ -n "$top" ] && [ "$(echo "$top" | wc -l)" -eq 1 ] || die "$1: not one top directory"
    echo "$top"
}

# offline_tree WORK ARCHIVE SOURCE_TARBALL: extract the tarball and the archive in WORK, with
# WORK/cargo-home's configuration taking the crates from the archive only; prints the source dir
offline_tree() {
    local top
    top=$(top_dir "$3")
    tar -C "$1" -xf "$3"
    tar -C "$1" -xf "$2"
    [ -d "$1/$top-vendor/vendor" ] || die "$2: no $top-vendor/vendor directory"
    write_cargo_config "$1/cargo-home" "$1/$top-vendor/vendor"
    echo "$1/$top"
}

# check_archive ARCHIVE SOURCE_TARBALL UPDATE...
check_archive() {
    local archive=$1 tarball=$2 work src u spec ver
    shift 2
    work=$(mktemp -d)
    WORKDIRS+=("$work")
    src=$(offline_tree "$work" "$archive" "$tarball")
    (
        cd "$src"
        export CARGO_HOME="$work/cargo-home" CARGO_NET_OFFLINE=true
        cargo fetch --frozen
        echo "check: $(basename "$src")'s Cargo.lock: every crate is in the archive"
        for u in "$@"; do
            read -r spec ver <<< "$u"
            cp -p Cargo.lock Cargo.lock.orig
            cp "$work/$(basename "$src")-vendor/$(lock_name "$spec" "$ver")" Cargo.lock
            cargo fetch --frozen
            mv Cargo.lock.orig Cargo.lock
            echo "check: $(basename "$src")'s Cargo.lock with $spec at $ver: every crate is in the archive"
        done
    )
}

# licence_texts ARCHIVE SOURCE_TARBALL PACKAGE FEATURES TARGETS UPDATE...: the licence of every
# crate that PACKAGE (with FEATURES) depends on, for each of TARGETS (space-separated), with the
# tarball's Cargo.lock and with the archive's Cargo.lock of each UPDATE: its licence expression,
# then the licence files at the top of its directory, without CRs and trailing blanks; a text
# already shown (another crate's identical file) is named, not repeated. Proc-macro crates and
# their dependencies are included (cargo tree -e normal lists them). The local packages (the
# tarball's own) are not.
licence_texts() {
    local archive=$1 tarball=$2 pkg=$3 features=$4 targets=$5 work src u spec ver t
    shift 5
    work=$(mktemp -d)
    WORKDIRS+=("$work")
    src=$(offline_tree "$work" "$archive" "$tarball")
    (
        cd "$src"
        export CARGO_HOME="$work/cargo-home" CARGO_NET_OFFLINE=true
        tree() {
            for t in $targets; do
                cargo tree --frozen -q -e normal -p "$pkg" ${features:+--features "$features"} --target "$t" \
                    --prefix none -f '{p}|{l}'
            done
        }
        tree
        for u in "$@"; do
            read -r spec ver <<< "$u"
            cp -p Cargo.lock Cargo.lock.orig
            cp "$work/$(basename "$src")-vendor/$(lock_name "$spec" "$ver")" Cargo.lock
            tree
            mv Cargo.lock.orig Cargo.lock
        done
    ) > "$work/tree"
    # "name vX.Y.Z|licence", " (proc-macro)" after the version, " (*)" at the end of a repeat; a
    # local package has its path after the version: "name vX.Y.Z (/path)|licence"
    sed 's/ (proc-macro)//; s/ (\*)$//' "$work/tree" |
        awk -F'|' '{ split($1, p, " "); if (p[3] != "") next; sub(/^v/, "", p[2]); print p[1] "\t" p[2] "\t" $2 }' |
        LC_ALL=C sort -u > "$work/crates"
    echo "The Rust crates that $(basename "$src")'s library is built from (its dependencies, proc-macros"
    echo "and their dependencies included), each with its licence (its Cargo.toml's) and the licence files"
    echo "of its crate (their source is $(basename "$archive"), on Natron's SDK source mirror). Made by"
    echo "Natron's tools/license/cargo-vendor-archive.sh:"
    printf '  cargo-vendor-archive.sh licenses'
    for u in "$@"; do printf " -u '%s'" "$u"; done
    printf " -p %s%s -t '%s' %s %s\n" "$pkg" "${features:+ -F $features}" "$targets" "$(basename "$archive")" "$(basename "$tarball")"
    local name v lic d f sum authors
    : > "$work/seen"
    while IFS=$'\t' read -r name v lic; do
        d="$work/$(basename "$src")-vendor/vendor/$name-$v"
        [ -d "$d" ] || die "$name $v: not in the archive"
        printf '\n==== %s %s (%s)\n' "$name" "$v" "${lic:-no licence field}"
        local found=0
        for f in "$d"/*; do
            [ -f "$f" ] || continue
            case "$(basename "$f" | tr '[:lower:]' '[:upper:]')" in
                LICEN[CS]E*|COPYING*|COPYRIGHT*|NOTICE*|UNLICENSE*) ;;
                *) continue ;;
            esac
            found=1
            # (without CRs and trailing blanks: some crates have CRLF files)
            sed 's/[[:space:]]*$//' "$f" > "$work/text"
            sum=$(cksum < "$work/text" | tr ' ' _)
            if grep -q "^$sum " "$work/seen"; then
                printf -- '---- %s: the same text as %s\n' "$(basename "$f")" "$(grep "^$sum " "$work/seen" | head -n 1 | cut -d' ' -f2-)"
            else
                echo "$sum $name $v, $(basename "$f")" >> "$work/seen"
                printf -- '---- %s\n' "$(basename "$f")"
                cat "$work/text"
                [ -z "$(tail -c 1 "$work/text")" ] || echo
            fi
        done
        if [ "$found" = 0 ]; then
            echo "cargo-vendor-archive.sh: $name $v ($lic) has no licence file" >&2
            authors=$(sed -n 's/^authors = \[\(.*\)\]$/\1/p' "$d/Cargo.toml" | tr -d '"')
            printf -- '---- no licence file in the crate; its authors (Cargo.toml): %s\n' "${authors:-none listed}"
            echo "     The text of its licence: MIT, at the end of this file; MPL-2.0: LICENSE-MPL-2.0.txt;"
            echo "     Apache-2.0: LICENSE-Apache-2.0.txt."
        fi
    done < "$work/crates"
    cat <<'EOF'

==== The MIT License, for the crates above that have no licence file
Copyright (c) <the crate's authors, above>

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
associated documentation files (the "Software"), to deal in the Software without restriction,
including without limitation the rights to use, copy, modify, merge, publish, distribute,
sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or
substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT
OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
EOF
}

create_archive() {
    local out=$1 tarball=$2 work top u spec ver tar sha
    shift 2
    tar=$(gnu_tar)
    mkdir -p "$out"
    out=$(cd "$out" && pwd)
    work=$(mktemp -d)
    WORKDIRS+=("$work")
    top=$(top_dir "$tarball")
    tar -C "$work" -xf "$tarball"
    mkdir -p "$work/out/$top-vendor"
    (
        cd "$work/$top"
        # (an empty CARGO_HOME: no configuration or source replacement of the user's)
        export CARGO_HOME="$work/cargo-home"
        cargo vendor --locked --versioned-dirs "$work/out/$top-vendor/vendor" > /dev/null
        for u in "$@"; do
            read -r spec ver <<< "$u"
            cp -p Cargo.lock Cargo.lock.orig
            cargo update -p "$spec" --precise "$ver"
            cmp -s Cargo.lock Cargo.lock.orig && die "cargo update -p $spec --precise $ver changed nothing"
            cp Cargo.lock "$work/out/$top-vendor/$(lock_name "$spec" "$ver")"
            cargo vendor --locked --versioned-dirs --no-delete "$work/out/$top-vendor/vendor" > /dev/null
            mv Cargo.lock.orig Cargo.lock
        done
    )
    {
        echo "The Rust crates of $top's Cargo.lock, from crates.io, for building it offline."
        echo "Made by Natron's tools/license/cargo-vendor-archive.sh (https://github.com/NatronGitHub/Natron):"
        printf '  cargo-vendor-archive.sh create'
        for u in "$@"; do printf " -u '%s'" "$u"; done
        printf ' -o OUTDIR %s\n' "$(basename "$tarball")"
        for u in "$@"; do
            read -r spec ver <<< "$u"
            echo "$(lock_name "$spec" "$ver"): the Cargo.lock that \`cargo update -p $spec --precise $ver\` made of it."
        done
        echo "Each crate keeps its own licence files; vendor/<crate>-<version>/Cargo.toml names its licence."
    } > "$work/out/$top-vendor/README.txt"
    (
        cd "$work/out"
        LC_ALL=C "$tar" --sort=name --mtime=@0 --owner=0 --group=0 --numeric-owner --format=gnu \
            --mode='u+rwX,go=rX' -cf - "$top-vendor"
    ) | xz -9 -T1 > "$out/$top-vendor.tar.xz"
    check_archive "$out/$top-vendor.tar.xz" "$tarball" "$@"
    sha=$(sha256sum "$out/$top-vendor.tar.xz" 2> /dev/null | cut -d' ' -f1 || shasum -a 256 "$out/$top-vendor.tar.xz" | cut -d' ' -f1)
    echo "$out/$top-vendor.tar.xz: sha256 $sha, $(wc -c < "$out/$top-vendor.tar.xz" | tr -d ' ') bytes, $(ls "$work/out/$top-vendor/vendor" | wc -l | tr -d ' ') crates"
}

main() {
    local cmd=${1:-} out="" updates=() pkg="" features="" targets=""
    [ $# -gt 0 ] && shift
    while getopts "u:o:p:F:t:" o; do
        case "$o" in
            p) pkg=$OPTARG ;;
            F) features=$OPTARG ;;
            t) targets=$OPTARG ;;
            u) updates+=("$OPTARG") ;;
            o) out=$OPTARG ;;
            *) die "unknown option" ;;
        esac
    done
    shift $((OPTIND - 1))
    case "$cmd" in
        create)
            [ -n "$out" ] && [ $# -eq 1 ] || die "usage: create [-u 'SPEC VERSION']... -o OUTDIR SOURCE_TARBALL"
            create_archive "$out" "$1" ${updates[@]+"${updates[@]}"} ;;
        check)
            [ $# -eq 2 ] || die "usage: check [-u 'SPEC VERSION']... ARCHIVE SOURCE_TARBALL"
            check_archive "$1" "$2" ${updates[@]+"${updates[@]}"} ;;
        licenses)
            [ -n "$pkg" ] && [ -n "$targets" ] && [ $# -eq 2 ] || die "usage: licenses [-u 'SPEC VERSION']... -p PACKAGE [-F FEATURES] -t TARGETS ARCHIVE SOURCE_TARBALL"
            licence_texts "$1" "$2" "$pkg" "$features" "$targets" ${updates[@]+"${updates[@]}"} ;;
        *) die "usage: create|check|licenses (see the header of $0)" ;;
    esac
}

main "$@"
