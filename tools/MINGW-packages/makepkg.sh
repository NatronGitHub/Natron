#!/bin/sh
# Build the package in the current directory for the environment of this MSYS2 shell (UCRT64),
# with Natron's makepkg configuration (makepkg_natron.conf: x86-64-v2 on x86-64), after importing
# the public keys of the signers of its sources (keys/pgp, import_pgp_keys.sh).
"$(cd "$(dirname "$0")" && pwd)/import_pgp_keys.sh" . || exit 1
MINGW_ARCH="$(echo "${MSYSTEM}" | tr "[:upper:]" "[:lower:]")" makepkg-mingw \
    --config "$(cd "$(dirname "$0")" && pwd)/makepkg_natron.conf" -LfC
