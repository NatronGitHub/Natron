#!/bin/sh
# Prints the libmv files that Natron bundles: the sources that Natron compiles
# (SOURCES below; CMakeLists.txt reads them back from files.txt) and every libmv
# header that they include, directly or not (#include "libmv/..."), relative to
# DIR, sorted.
# usage: ./mkfiles.sh [DIR] > files.txt   (DIR contains libmv/; default: .)
# Run on a fresh extraction (Blender's intern/libmv), it lists the files to copy
# (update.sh does that).
SOURCES="
libmv/autotrack/autotrack.cc
libmv/autotrack/predict_tracks.cc
libmv/autotrack/tracks.cc
libmv/image/array_nd.cc
libmv/image/convolve.cc
libmv/multiview/conditioning.cc
libmv/multiview/homography.cc
libmv/multiview/projection.cc
libmv/numeric/numeric.cc
libmv/tracking/track_region.cc
"
cd "${1:-.}" || exit 1
todo="$SOURCES"
seen=""
while [ -n "$todo" ]; do
    next=""
    for f in $todo; do
        case " $seen " in *" $f "*) continue ;; esac
        [ -f "$f" ] || { echo "mkfiles.sh: missing $f" >&2; exit 1; }
        seen="$seen $f"
        next="$next $(sed -n 's/^[[:space:]]*#[[:space:]]*include[[:space:]]*"\(libmv\/[^"]*\)".*/\1/p' "$f")"
    done
    todo="$next"
done
echo $seen | tr ' ' '\n' | LC_ALL=C sort
