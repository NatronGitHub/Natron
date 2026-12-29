#!/bin/bash
# see https://github.com/videolan/x265/blob/master/build/msys/multilib.sh

set -e
#set -x

# ENABLE_ALPHA (HEVC with an alpha layer, for FFmpeg's libx265 yuva420p: Natron #2933) in every
# library of the multilib build: it is in x265_config.h, which the three must agree on
if [ "$ARCH" != "x86_64" ] && [ "$ARCH" != "arm64" ]; then
    # no multilib on i386 or ppc
    exec "$CONFIGURE" "$@" -DENABLE_ALPHA=ON
fi

# gcc version 4.8 or higher required for -DENABLE_HDR10_PLUS=ON
args=( -DLINKED_10BIT=ON -DLINKED_12BIT=ON -DEXTRA_LINK_FLAGS=-L. -DEXTRA_LIB='x265_main10.a;x265_main12.a' -DENABLE_ALPHA=ON )
high_bit_depth_args=( -DHIGH_BIT_DEPTH=ON -DEXPORT_C_API=OFF -DENABLE_SHARED=OFF -DENABLE_CLI=OFF -DENABLE_ALPHA=ON )

[ -d ../10bit-$ARCH ] || mkdir ../10bit-$ARCH
(cd ../10bit-$ARCH && "$CONFIGURE" "$@" "${high_bit_depth_args[@]}")

[ -d ../12bit-$ARCH ] || mkdir ../12bit-$ARCH
(cd ../12bit-$ARCH && "$CONFIGURE" "$@" "${high_bit_depth_args[@]}" -DMAIN12=ON)

"$CONFIGURE" "$@" "${args[@]}"
