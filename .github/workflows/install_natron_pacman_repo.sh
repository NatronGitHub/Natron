#!/bin/bash

NATRON_DIR=
NATRON_REPO_DIR=
# SDK_FLAVOUR=qt6: for the Qt 6 builds (natron-build-deps-qt6, RB-2.7): the same repository,
# without the Qt 5 overrides (natron_repo_common.sh)
if [[ -z $1 || -z $2 ]]; then
  echo "Usage: [SDK_FLAVOUR=qt5|qt6] $(basename $0) <natron_directory> <natron_repo_directory>"
  exit 1
else
  NATRON_DIR=$(realpath $1)
  NATRON_REPO_DIR=$(realpath $2)
fi

source ${NATRON_DIR}/tools/MINGW-packages/natron_repo_common.sh

if [[ ! -d ${NATRON_REPO_DIR} ]]; then
    mkdir ${NATRON_REPO_DIR}
fi

cd ${NATRON_REPO_DIR}

WINDOWS_PACMAN_REPO_VERSION=`cat ${NATRON_DIR}/tools/MINGW-packages/windows_pacman_repo_version.txt`
# One repository per MSYS2 environment: the UCRT64 one keeps its original name.
if [[ "${MSYSTEM}" == "UCRT64" ]]; then
    ZIP_FILENAME="natron_package_repo-${WINDOWS_PACMAN_REPO_VERSION}.zip"
else
    ZIP_FILENAME="natron_package_repo-${MSYSTEM,,}-${WINDOWS_PACMAN_REPO_VERSION}.zip"
fi

# Try the repository the build is running from before upstream, so a fork that
# has rebuilt the packages can publish them on its own release instead of being
# limited to whatever upstream last shipped. Falling straight through to the
# upstream release keeps behaviour identical for NatronGitHub itself.
UPSTREAM_REPO_URL="https://github.com/NatronGitHub/Natron"
REPO_RELEASE_PATH="releases/download/windows-mingw-package-repo/${ZIP_FILENAME}"
REPO_URLS=()
if [[ -n "${GITHUB_REPOSITORY:-}" ]]; then
    REPO_URLS+=("${GITHUB_SERVER_URL:-https://github.com}/${GITHUB_REPOSITORY}")
fi
if [[ "${REPO_URLS[0]:-}" != "${UPSTREAM_REPO_URL}" ]]; then
    REPO_URLS+=("${UPSTREAM_REPO_URL}")
fi
# A repository that is already there (e.g. the artifact of a "Build pacman repo" run, downloaded by
# build_installer.yml) is used as is.
if [[ -e "${NATRON_REPO_DIR}/natron.db.tar.gz" ]]; then
    echo "Using the package repository already in ${NATRON_REPO_DIR}"
    REPO_URLS=()
fi
# fetch URL FILE: download URL into FILE (-O: never FILE.1), retrying on network errors and on HTTP 429
# and 5xx (wget retries an HTTP error only if it is listed)
fetch() {
    wget --tries=10 --waitretry=10 --retry-on-host-error --retry-connrefused \
        --retry-on-http-error=429,500,502,503,504 --no-verbose -O "$2" "$1"
}
# sha256_ok ZIP: ZIP matches the checksum of ZIP.sha256 (sha256sum format, uploaded with it by
# sdk_release.sh). This catches a corrupt or truncated download and a zip replaced without its
# checksum; a zip republished with its new .sha256 still passes (#2168).
sha256_ok() {
    local expected actual
    expected=$(tr -d '\r' < "$1.sha256" | awk 'NR == 1 { print tolower($1) }')
    actual=$(sha256sum "$1" | awk '{ print $1 }')
    if ! [[ "$expected" =~ ^[0-9a-f]{64}$ ]]; then
        echo "::warning::$1.sha256 has no sha256"
        return 1
    elif [[ "$actual" != "$expected" ]]; then
        echo "::warning::$1: sha256 $actual, expected $expected (from $1.sha256)"
        return 1
    fi
}
for repo_url in "${REPO_URLS[@]}"; do
    echo "Trying ${repo_url}/${REPO_RELEASE_PATH}"
    # wget leaves an empty or truncated file behind on failure, and a truncated zip can also
    # come from an interrupted transfer, so remove it unless its checksum matches and it is a
    # valid zip. A zip without its .sha256 is not used either.
    if fetch "${repo_url}/${REPO_RELEASE_PATH}" "${ZIP_FILENAME}" &&
           fetch "${repo_url}/${REPO_RELEASE_PATH}.sha256" "${ZIP_FILENAME}.sha256" &&
           sha256_ok "${ZIP_FILENAME}" && unzip -tq "${ZIP_FILENAME}" > /dev/null; then
        echo "Fetched ${ZIP_FILENAME} from ${repo_url} (sha256 checked)"
        rm -f "${ZIP_FILENAME}.sha256"
        break
    fi
    rm -f "${ZIP_FILENAME}" "${ZIP_FILENAME}.sha256"
done

if [[ -e "${NATRON_REPO_DIR}/natron.db.tar.gz" && ! -e ${ZIP_FILENAME} ]]; then
    :
elif [[ -e ${ZIP_FILENAME} ]]; then
    unzip ${ZIP_FILENAME}
elif [[ "${NATRON_REPO_NO_LOCAL_BUILD:-}" == "1" ]]; then
    # (build_installer.yml: building the whole repository takes hours, and needs Inno Setup)
    echo "::error::no ${ZIP_FILENAME} with a matching .sha256 on the windows-mingw-package-repo release (see the warnings above): publish both (sdk_release.sh upload does), or (manual runs only) run the workflow with pacman_repo_run_id set to a \"Build pacman repo\" run of version ${WINDOWS_PACMAN_REPO_VERSION}"
    exit 1
else
    echo "Failed to fetch ${ZIP_FILENAME}"

    echo "Building pacman repo locally."

    # install necessary dependencies for building pacman repo.
    pacman -S --needed --noconfirm git base-devel

    ${NATRON_DIR}/tools/MINGW-packages/build_natron_package_repo.sh ${NATRON_REPO_DIR}
fi

UNIX_NATRON_REPO_DIR=`cygpath -u ${NATRON_REPO_DIR}`
natron_repo_init ${UNIX_NATRON_REPO_DIR}

# Natron packages that replace MSYS2's (e.g. freetype with the ULABS fix, #1287)
# are never picked by pacman from the [natron] repository on its own. Those of the
# SDK_FLAVOUR (default qt5; qt6: not qt5-base, natron_repo_overrides).
natron_repo_install_overrides || exit 1
