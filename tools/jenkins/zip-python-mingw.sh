#!/bin/bash

# Create Python3 embed zip for msys2/mingw

set -e # Exit immediately if a command exits with a non-zero status
set -u # Treat unset variables as an error when substituting.
set -x

# PYDIR: Path to python lib path
PYTEMP=${PYTEMP:-${PYDIR}/zip_tmp}
PYVER=${PYVER:?PYVER must be set, e.g. 3.13}
PYVERNODOT=${PYVERNODOT:-`echo ${PYVER} | sed -e 's/\.//g'`}

# The package that installed Python ${PYVER} in the MSYS2 environment (UCRT64, CLANG64,
# CLANGARM64...), for its pristine standard library: Natron's natron_python3.13 (from the
# [natron] repository, tools/MINGW-packages/mingw-w64-python3.13), or MSYS2's python
: "${MINGW_PACKAGE_PREFIX:?run this in an MSYS2 MinGW shell}"
: "${MINGW_PREFIX:?run this in an MSYS2 MinGW shell}"
: "${MSYSTEM:?run this in an MSYS2 MinGW shell}"
PY_PKG_NAME=`pacman -Qqo "${MINGW_PREFIX}/lib/python${PYVER}/os.py"`
PY_PKG=`pacman -Q ${PY_PKG_NAME} | awk '{print $2}'`
PY_PKG_FILE="${PY_PKG_NAME}-${PY_PKG}-any.pkg.tar.zst"
PY_PKG_URL="https://repo.msys2.org/mingw/${MSYSTEM,,}/${PY_PKG_FILE}"
PACMAN_CACHE="/var/cache/pacman/pkg"

# Stdlib packages to embed. Plain top-level modules are picked up by the *.py
# glob below, so only directories belong here. Watch for modules that turn into
# packages between releases: pathlib and sysconfig did so in 3.13, string in
# 3.14. They stop being covered by the glob and silently vanish from the zip
# unless they are listed here. Entries that no longer exist are skipped, so
# names kept for older Pythons are harmless (both lib2to3, deprecated since
# 3.11, and msilib, removed by PEP 594, are gone in 3.13).
PYDIRS="
asyncio
collections
compression
concurrent
ctypes
curses
dbm
email
encodings
html
http
importlib
json
lib2to3
logging
msilib
multiprocessing
pathlib
pydoc_data
re
sqlite3
string
sysconfig
tomllib
unittest
urllib
wsgiref
xml
xmlrpc
zipfile
zoneinfo
"

EMBED="${PYTEMP}/python${PYVERNODOT}"
SRC="${PYTEMP}${MINGW_PREFIX}/lib/python${PYVER}"

mkdir -p "${EMBED}"

if [ ! -d "${PACMAN_CACHE}" ]; then
    mkdir -p "${PACMAN_CACHE}"
fi
if [ ! -f "${PACMAN_CACHE}/${PY_PKG_FILE}" ]; then
    # (pacman checks the package signature; the installed version must still be the one of the
    # sync database)
    pacman -Sw --noconfirm --cachedir "${PACMAN_CACHE}" "${PY_PKG_NAME}"
fi
if [ ! -f "${PACMAN_CACHE}/${PY_PKG_FILE}" ]; then
    echo "Error: ${PY_PKG_FILE} (the installed ${PY_PKG_NAME}) is not in ${PACMAN_CACHE}, and pacman -Sw got another version: update ${PY_PKG_NAME} (MSYS2's python: ${PY_PKG_URL}; natron_python${PYVER}: the [natron] repository)"
    exit 1
fi
if [ ! -d "${SRC}" ]; then
    tar xf "${PACMAN_CACHE}/${PY_PKG_FILE}" -C "${PYTEMP}"
fi

for dir in ${PYDIRS}; do
    # PYDIRS is a fixed list but the stdlib keeps shrinking: Python 3.13
    # removed lib2to3 (deprecated) and msilib (PEP 594). Treat an absent module
    # as expected.
    if [ -d "${SRC}/${dir}" ]; then
        cp -a "${SRC}/${dir}" "${EMBED}/"
    else
        echo "Note: ${dir} is not part of this Python's stdlib, skipping"
    fi
done

mkdir -p "${EMBED}/site-packages"
cp -a "${SRC}/"*.py "${EMBED}/"

(cd ${EMBED} ; find . -name "__pycache__" -type d -exec rm -r {} +)
(cd ${EMBED} ; find . -name "test" -type d -exec rm -r {} +)
(cd ${EMBED} ; find . -name "tests" -type d -exec rm -r {} +)

python${PYVER} -m compileall -b -f ${EMBED}

(cd ${EMBED} ; find . -name "__pycache__" -type d -exec rm -r {} +)
(cd ${EMBED} ; find . -name "*.py" -type f -delete)
(cd ${EMBED} ; find . -name "*.exe" -type f -delete)
(cd ${EMBED} ; find . -name "*.bat" -type f -delete)
(cd ${EMBED} ; find . -name "README.*" -type f -delete)

(cd ${EMBED} ;  zip -9 -r ${PYDIR}/../python${PYVERNODOT}.zip .)

(cd "$PYDIR" ;
mv site-packages lib-dynload _sysconfigdata*.py* ..
cd ..
rm -rf python${PYVER}
mkdir python${PYVER}
mv site-packages lib-dynload _sysconfigdata*.py* python${PYVER}/
)

rm -f ${PYDIR}/site-packages/sphinxcontrib* || true
rm -f ${PYDIR}/site-packages/*.dll.a || true
