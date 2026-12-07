#!/bin/sh
# Re-extracts libmv from a Blender checkout, trims it to the files Natron
# compiles (see mkfiles.sh), and applies the local patches. See README.Natron.
# usage: cd libs/libmv && ./update.sh BLENDER_GIT_DIR COMMIT
# BLENDER_GIT_DIR may be a blobless clone (git clone --filter=blob:none).
set -e
[ $# -eq 2 ] || { echo "usage: $0 BLENDER_GIT_DIR COMMIT" >&2; exit 1; }
here=$(pwd)
[ -f "$here/README.Natron" ] && [ -x "$here/mkfiles.sh" ] || { echo "$0: run it from libs/libmv" >&2; exit 1; }
tmp=$(mktemp -d "${TMPDIR:-/tmp}/libmv-update.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
git -C "$1" archive "$2" intern/libmv | tar -x -C "$tmp"
src="$tmp/intern/libmv"
"$here/mkfiles.sh" "$src" > "$tmp/files.txt"
rm -rf "$here/libmv"
while read -r f; do
    mkdir -p "$here/$(dirname "$f")"
    cp "$src/$f" "$here/$f"
done < "$tmp/files.txt"
cp "$src/ChangeLog" "$here/ChangeLog"
for p in "$here"/patches/*.patch; do
    echo "applying $(basename "$p")"
    patch -s -p1 -d "$here" < "$p"
done
"$here/mkfiles.sh" "$here" > "$here/files.txt"
cmp -s "$tmp/files.txt" "$here/files.txt" || echo "$0: the patches change the include closure; check files.txt and CMakeLists.txt" >&2
echo "Now update the commit, the date, the file list and the patches in README.Natron."
