#!/bin/sh
# Build the package in the current directory for the environment of this MSYS2 shell (UCRT64),
# with Natron's makepkg configuration (makepkg_natron.conf: x86-64-v2 on x86-64).
MINGW_ARCH="$(echo "${MSYSTEM}" | tr "[:upper:]" "[:lower:]")" makepkg-mingw \
    --config "$(cd "$(dirname "$0")" && pwd)/makepkg_natron.conf" -LfC
