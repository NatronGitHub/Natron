#!/bin/bash
# Usage: import_pgp_keys.sh [PACKAGE_DIRECTORY]
#
# Import the public keys of the signers of a package's sources, keys/pgp/<FINGERPRINT>.asc in
# its directory (the current directory by default), into the GnuPG keyring that makepkg checks
# signatures with (the user's), so that makepkg verifies the signed sources of the PKGBUILD's
# validpgpkeys on a build machine that has never seen those keys, such as a CI runner. gpg is the
# one in PATH, as makepkg's. keys/pgp is Arch Linux's layout for the keys of a package's
# validpgpkeys. Each file must hold the one key whose fingerprint is its name, and makepkg still
# accepts a signature only from a key listed in validpgpkeys. Nothing is fetched: a package
# without keys/pgp imports nothing.
set -euo pipefail

dir="${1:-.}"
shopt -s nullglob
for key in "${dir}"/keys/pgp/*.asc; do
    name=$(basename "${key}" .asc)
    # (the fingerprints of the primary keys in the file, without importing it)
    fprs=$(gpg --batch --no-auto-key-retrieve --with-colons --show-keys "${key}" |
               awk -F: '$1 == "pub" { p = 1; next } p && $1 == "fpr" { print $10; p = 0 }')
    if [[ "${fprs}" != "${name}" ]]; then
        echo "Error: ${key} must hold exactly the key ${name}, it holds: ${fprs:-no key}" >&2
        exit 1
    fi
    echo "Importing the PGP key ${name} (${key})"
    gpg --batch --no-auto-key-retrieve --import "${key}"
done
