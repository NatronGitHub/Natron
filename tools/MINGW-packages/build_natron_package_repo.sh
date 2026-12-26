#!/bin/bash
set -e
#set -x
BUILD_SCRIPT_DIR=$(realpath $(dirname "${BASH_SOURCE[0]}"))

# Natron's own builds of packages that MSYS2 doesn't provide in the form Natron
# needs (a pinned version, Natron patches, or a licence variant). Everything
# else comes from MSYS2 itself (see the natron-build-deps-* meta-packages).
# Built for the environment of the calling shell (UCRT64 or CLANGARM64); a
# package whose mingw_arch doesn't list it is skipped.
# mingw-w64-freetype, mingw-w64-qt5-base (CLANGARM64 only) and
# mingw-w64-libultrahdr replace MSYS2's packages (NATRON_REPO_OVERRIDES in
# natron_repo_common.sh), and are built first so that the packages that follow
# are built and checked with them.
PKGS="
mingw-w64-freetype
mingw-w64-qt5-base
mingw-w64-libultrahdr
mingw-w64-libraw-gpl3
mingw-w64-libraw-lgpl
mingw-w64-openimageio
mingw-w64-seexpr-git
mingw-w64-ffmpeg-gpl2
mingw-w64-ffmpeg-lgpl
mingw-w64-libheif-lgpl
mingw-w64-libtiff-lgpl
mingw-w64-imagemagick
mingw-w64-osmesa
mingw-w64-natron-build-deps-common
mingw-w64-natron-build-deps-qt5
mingw-w64-natron-build-deps-qt6
"

source "${BUILD_SCRIPT_DIR}/natron_repo_common.sh"

# The log of each package is a collapsed group in GitHub Actions (::group::), and the job ends
# with the result and time of each package; a failure is annotated (::error::) with the last
# lines of the package's build log, outside the group.
PKG_RESULTS=()
PKG_CURRENT=
PKG_MARK=$(mktemp)
pkg_begin() {
  PKG_CURRENT=$1
  PKG_START=${SECONDS}
  touch "${PKG_MARK}"
  if [[ -n ${GITHUB_ACTIONS:-} ]]; then echo "::group::${PKG_CURRENT}"; fi
}
# pkg_end RESULT
pkg_end() {
  if [[ -n ${GITHUB_ACTIONS:-} ]]; then echo "::endgroup::"; fi
  PKG_RESULTS+=("$(printf '%-40s %-8s %3d min' "${PKG_CURRENT}" "$1" $(( (SECONDS - PKG_START) / 60 )))")
  PKG_CURRENT=
}
build_summary() {
  local failed=${PKG_CURRENT} log
  if [[ -n ${failed} ]]; then
    pkg_end failed
    # (makepkg -L: the build logs in the package directory)
    log=$(find "${BUILD_SCRIPT_DIR}/${failed}" -maxdepth 1 -name '*.log' -newer "${PKG_MARK}" -exec ls -t {} + 2> /dev/null | head -n 1)
    echo "::error::${failed} failed${log:+, last lines of $(basename "${log}"):}"
    if [[ -n ${log} ]]; then tail -n 40 "${log}"; fi
  fi
  rm -f "${PKG_MARK}"
  if (( ${#PKG_RESULTS[@]} )); then
    echo "Packages (built, cached: already in the repository, skipped: not for ${MINGW_ARCH:-}):"
    printf '  %s\n' "${PKG_RESULTS[@]}"
    if [[ -n ${GITHUB_STEP_SUMMARY:-} ]]; then
      { echo "### Packages (${MSYSTEM:-})"; echo '```'; printf '%s\n' "${PKG_RESULTS[@]}"; echo '```'; } >> "${GITHUB_STEP_SUMMARY}"
    fi
  fi
  natron_repo_cleanup
}
trap build_summary EXIT

NATRON_REPO_DIR=
if [[ -z $1 ]]; then
  echo "Usage: $(basename $0) <natron_repo_directory>"
  exit 1
else
  NATRON_REPO_DIR=$(realpath $1)
fi

# The packages are built for UCRT64 (x86-64, gcc) and CLANGARM64 (ARM64, clang,
# #1494), as listed in the mingw_arch of each PKGBUILD: MSYS2's MINGW64 lacks
# several of their dependencies.
case "${MSYSTEM:-}" in
  UCRT64|CLANGARM64) ;;
  *)
    echo "Run this script from an MSYS2 UCRT64 or CLANGARM64 shell (current: MSYSTEM=${MSYSTEM:-unset})."
    exit 1
    ;;
esac
if [[ -z "${MINGW_PACKAGE_PREFIX:-}" ]]; then
  echo "MINGW_PACKAGE_PREFIX is not set: run this script from an MSYS2 ${MSYSTEM} login shell."
  exit 1
fi
# makepkg-mingw builds for the architectures in MINGW_ARCH.
MINGW_ARCH="${MSYSTEM,,}"
# Natron's makepkg configuration: MSYS2's, with x86-64-v2 on x86-64 (see the file)
MAKEPKG_CONF_NATRON="${BUILD_SCRIPT_DIR}/makepkg_natron.conf"
echo "Building the Natron packages for ${MSYSTEM} (${MINGW_PACKAGE_PREFIX})."

# pkg_builds_here <package directory>: whether the mingw_arch of its PKGBUILD lists MINGW_ARCH
pkg_builds_here() {
  (
    # mingw_arch is a plain array assignment in every PKGBUILD: read only that line
    mingw_arch=()
    eval "$(grep -E '^mingw_arch=' "$1/PKGBUILD")"
    for a in "${mingw_arch[@]}"; do
      [[ "$a" == "${MINGW_ARCH}" ]] && exit 0
    done
    exit 1
  )
}

# makepkg_srcdest: where makepkg keeps its clones, resolved as makepkg does: SRCDEST from the
# environment, else from the configuration (Natron's, which reads /etc/makepkg.conf and its
# makepkg.conf.d, then the user's), else the package directory
makepkg_srcdest() {
  if [[ -n ${SRCDEST:-} ]]; then
    printf '%s\n' "${SRCDEST}"
    return
  fi
  (
    set +eu
    # shellcheck source=/dev/null
    source "${MAKEPKG_CONF_NATRON}" > /dev/null 2>&1
    if [[ -r ${XDG_CONFIG_HOME:-${HOME}/.config}/pacman/makepkg.conf ]]; then
      # shellcheck source=/dev/null
      source "${XDG_CONFIG_HOME:-${HOME}/.config}/pacman/makepkg.conf" > /dev/null 2>&1
    elif [[ -r ${HOME}/.makepkg.conf ]]; then
      # shellcheck source=/dev/null
      source "${HOME}/.makepkg.conf" > /dev/null 2>&1
    fi
    printf '%s\n' "${SRCDEST:-${PWD}}"
  )
}

# msys2_verify_sig SIG FILE: whether SIG is a good signature of FILE by a key that pacman's
# keyring trusts, by pacman-key --verify's rule (msys2-pacman's verify_sig: gpg succeeds and
# reports TRUST_FULLY or TRUST_ULTIMATE; also GOODSIG and VALIDSIG here). pacman-key refuses
# --verify when the keyring's gpg.conf lacks lock-never (check_keyring), as on GitHub's
# runners, where pacman still verifies with that keyring. gpg runs on a copy of the keyring
# (never written), with no options file, no key retrieval and no trust database update; its
# messages go to the job log, and its status lines (fd 1) are checked.
msys2_verify_sig() {
  local gpgdir home f status gpg
  gpgdir=$(pacman-conf GPGDir 2> /dev/null) || gpgdir=
  gpgdir=${gpgdir:-/etc/pacman.d/gnupg}
  home=$(mktemp -d) || return 1
  for f in pubring.gpg pubring.kbx trustdb.gpg; do
    if [[ -f ${gpgdir}/${f} ]]; then cp "${gpgdir}/${f}" "${home}/" || { rm -rf "${home}"; return 1; }; fi
  done
  # (MSYS2's own gpg, as pacman-key's, also when a MINGW gnupg comes first in PATH)
  gpg=gpg
  if [[ -x /usr/bin/gpg ]]; then gpg=/usr/bin/gpg; fi
  status=$("${gpg}" --homedir "${home}" --no-options --no-permission-warning --batch --lock-never \
             --no-auto-check-trustdb --no-auto-key-retrieve --status-fd 1 \
             --verify "$1" "$2") || { rm -rf "${home}"; return 1; }
  rm -rf "${home}"
  # (GOODSIG: not an expired signature or key, which pacman refuses too)
  grep -q '^\[GNUPG:\] GOODSIG ' <<< "${status}" &&
    grep -q '^\[GNUPG:\] VALIDSIG ' <<< "${status}" &&
    grep -qE '^\[GNUPG:\] TRUST_(FULLY|ULTIMATE)' <<< "${status}"
}

# seed_git_sources_from_msys2: in the current package directory, put the git sources that
# makepkg could not clone in place from MSYS2's source package of the same version, for a
# package that replaces MSYS2's ("Packages that replace MSYS2's" in README.md: MSYS2's
# PKGBUILD, a pkgrel with a decimal part, e.g. 4.1 for MSYS2's 4). invent.kde.org answers
# 403 to GitHub's runners (qt5-base, CLANGARM64). The source package is checked against
# MSYS2's signature (msys2_verify_sig, the keyring that pacman uses), from repo.msys2.org or from
# mirror.msys2.org. It holds makepkg's own bare clone of each git source (makepkg
# --allsource), which gets a new config (only its origin) and no hooks; makepkg takes it as
# its clone: it checks out the PKGBUILD's pinned commit and checks it against its sha256 as
# usual, and its fetch from the PKGBUILD's URL only warns when that fails. The PKGBUILD, its
# source URLs and its sha256sums are unchanged, and so are the SOURCES.txt that
# source-archive.sh writes.
seed_git_sources_from_msys2() {
  local srcinfo pkgbase pkgver pkgrel epoch srcpkg srcdest tmp s url name ref dest repo mirror got
  srcinfo=$(makepkg --printsrcinfo) || return 1
  pkgbase=$(awk '$1 == "pkgbase" {print $3; exit}' <<< "${srcinfo}")
  pkgver=$(awk '$1 == "pkgver" {print $3; exit}' <<< "${srcinfo}")
  pkgrel=$(awk '$1 == "pkgrel" {print $3; exit}' <<< "${srcinfo}")
  epoch=$(awk '$1 == "epoch" {print $3; exit}' <<< "${srcinfo}")
  # (not a package that replaces MSYS2's: no MSYS2 source package of that version)
  [[ ${pkgrel} == *.* ]] || return 0
  # MSYS2's file name: "<pkgbase>-[<epoch>~]<pkgver>-<pkgrel>.src.tar.zst"
  srcpkg="${pkgbase}-${epoch:+${epoch}~}${pkgver}-${pkgrel%%.*}.src.tar.zst"
  srcdest=$(makepkg_srcdest)
  tmp=
  while read -r s; do
    # "[name::]git+URL[#commit=...]": makepkg's clone is <name>, else the URL's last
    # component without .git
    url=${s#*::}
    [[ ${url} == git+* ]] || continue
    url=${url#git+}
    if [[ ${s} == *::* ]]; then
      name=${s%%::*}
    else
      name=${url%%#*}
      name=${name##*/}
      name=${name%.git}
    fi
    dest="${srcdest}/${name}"
    # (an empty directory counts as none, as for makepkg)
    if [[ -d ${dest} && -n $(ls -A "${dest}") ]]; then
      continue
    fi
    if [[ -z ${tmp} ]]; then
      tmp=$(mktemp -d) || return 1
      got=
      for mirror in https://repo.msys2.org https://mirror.msys2.org; do
        echo "Fetching ${srcpkg} from ${mirror} for its git sources ..."
        if curl -fsSL --retry 3 --connect-timeout 30 --speed-limit 10000 --speed-time 120 \
             -o "${tmp}/${srcpkg}" "${mirror}/mingw/sources/${srcpkg}" &&
           curl -fsSL --retry 3 --connect-timeout 30 \
             -o "${tmp}/${srcpkg}.sig" "${mirror}/mingw/sources/${srcpkg}.sig" &&
           msys2_verify_sig "${tmp}/${srcpkg}.sig" "${tmp}/${srcpkg}"; then
          got=1
          break
        fi
        rm -f "${tmp}/${srcpkg}" "${tmp}/${srcpkg}.sig"
      done
      [[ -n ${got} ]] || { echo "No signed ${srcpkg} from MSYS2."; rm -rf "${tmp}"; return 1; }
    fi
    repo="${tmp}/${pkgbase}/${name}"
    # (the clone only: its config and hooks are replaced below, before git runs in it)
    if ! { zstd -dcq "${tmp}/${srcpkg}" | tar -xf - -C "${tmp}" "${pkgbase}/${name}"; } ||
       [[ ! -f ${repo}/HEAD || ! -d ${repo}/objects || ! -d ${repo}/refs ]]; then
      echo "${srcpkg} has no git clone ${name}."
      rm -rf "${tmp}"
      return 1
    fi
    # (not makepkg's plain mirror clone: a .git file or commondir points git at another
    # repository, and a symlink would take the config write below out of tmp)
    if [[ -e ${repo}/.git || -L ${repo}/.git || -e ${repo}/commondir || -L ${repo}/commondir ||
          -n $(find "${repo}" -type l -print -quit) ]]; then
      echo "::warning::${srcpkg}'s clone ${name} has a .git, a commondir or a symlink: not used."
      rm -rf "${tmp}"
      return 1
    fi
    rm -rf "${repo}/hooks" "${repo}/objects/info/alternates" "${repo}/objects/info/http-alternates"
    # (makepkg's mirror clone, with its origin, the PKGBUILD's URL without #fragment or ?query,
    # which makepkg checks)
    s=${url%%#*}
    printf '[core]\n\trepositoryformatversion = 0\n\tbare = true\n[remote "origin"]\n\turl = %s\n\tfetch = +refs/*:refs/*\n\tmirror = true\n' \
      "${s%%\?*}" > "${repo}/config"
    # (the commit that the PKGBUILD pins, if it pins one; makepkg then checks its sha256)
    ref=$(sed -n -E 's/.*#commit=//p' <<< "${url}")
    if [[ -n ${ref} ]] && ! git -c core.hooksPath=/dev/null -C "${repo}" cat-file -e "${ref}^{commit}"; then
      echo "${srcpkg}'s clone ${name} lacks commit ${ref}."
      rm -rf "${tmp}"
      return 1
    fi
    # (an empty directory: replaced; mv would move the clone into it)
    if [[ -d ${dest} ]]; then rmdir "${dest}" || { rm -rf "${tmp}"; return 1; }; fi
    mv "${repo}" "${dest}" || { rm -rf "${tmp}"; return 1; }
    echo "::warning::Took the git clone ${name} from MSYS2's ${srcpkg}: ${url%%#*} could not be cloned."
  done < <(awk '$1 == "source" {print $3}' <<< "${srcinfo}")
  [[ -z ${tmp} ]] || rm -rf "${tmp}"
}

natron_repo_init ${NATRON_REPO_DIR}

for pkg_dir in ${PKGS}; do
  if ! pkg_builds_here "${BUILD_SCRIPT_DIR}/${pkg_dir}"; then
    echo "Skipping ${pkg_dir}: not built for ${MINGW_ARCH} (mingw_arch in its PKGBUILD)."
    PKG_RESULTS+=("$(printf '%-40s %-8s' "${pkg_dir}" skipped)")
    continue
  fi
  pkg_begin "${pkg_dir}"
  echo "Entering package directory ${pkg_dir}."
  cd "${BUILD_SCRIPT_DIR}/${pkg_dir}"

  # the first pkgname: a split package (qt5-base) also builds qt5-base-debug, which is not added
  PACKAGE_NAME=`makepkg --printsrcinfo | awk '$1 == "pkgname" {print $3; exit}'`

  # Check to see if the package is already in the natron repository. Only look
  # there: a package that replaces an MSYS2 package (mingw-w64-freetype) has
  # the same name as one in the MSYS2 repositories.
  if ! pacman -Sl natron 2>/dev/null | awk '{print $2}' | grep -qxF "${PACKAGE_NAME}"; then
    PKG_RESULT=built
    echo "Building ${PACKAGE_NAME} ..."

    # Print available disk space to facilitate GitHub action debugging.
    df -h

    # Remove any package files from previous builds.
    rm -f "${MINGW_PACKAGE_PREFIX}"-*-any.pkg.tar.*

    # Download and verify the sources first, and retry that once: the
    # ffmpeg.org download has timed out several times. makepkg resumes the
    # partial download. Only the download is retried; a build failure below
    # still fails immediately. A git source that could not be cloned is taken from
    # MSYS2's source package before the retry (seed_git_sources_from_msys2).
    if ! MINGW_ARCH="${MINGW_ARCH}" makepkg-mingw --config "${MAKEPKG_CONF_NATRON}" --verifysource --noconfirm; then
      echo "Downloading the sources of ${PACKAGE_NAME} failed, retrying once ..."
      seed_git_sources_from_msys2 || echo "Could not take the git sources of ${PACKAGE_NAME} from MSYS2's source package."
      sleep 30
      MINGW_ARCH="${MINGW_ARCH}" makepkg-mingw --config "${MAKEPKG_CONF_NATRON}" --verifysource --noconfirm
    fi

    time MINGW_ARCH="${MINGW_ARCH}" MAKEFLAGS="-j$(nproc)" makepkg-mingw --config "${MAKEPKG_CONF_NATRON}" -LfCcsr --needed --noconfirm

    echo "Build complete."

    for pkg_file in `find . -name "${MINGW_PACKAGE_PREFIX}-*-any.pkg.tar.*"`; do
      # not the separate debug info of a split package (qt5-base-debug: hundreds of MB, which
      # neither the builds nor the installers use)
      if [[ $(basename "${pkg_file}") == "${PACKAGE_NAME}"-debug-[0-9]* ]]; then
        echo "Not adding ${pkg_file} (debug info) to package repo."
        continue
      fi
      echo "Adding ${pkg_file} to package repo ..."
      natron_repo_add_package ${pkg_file}
    done
  else
    PKG_RESULT=cached
    echo "Skipping. ${PACKAGE_NAME} already in repository."
  fi

  # Install a package that replaces MSYS2's (NATRON_REPO_OVERRIDES) as soon as
  # it is in the repository, whether just built or restored from the cache,
  # without --overwrite: this also checks that it installs cleanly over MSYS2's.
  for name in ${NATRON_REPO_OVERRIDES}; do
    if [[ ${PACKAGE_NAME} == "${MINGW_PACKAGE_PREFIX}-${name}" ]]; then
      natron_repo_install_overrides
      break
    fi
  done

  echo "Leaving package directory ${pkg_dir}."
  cd "${BUILD_SCRIPT_DIR}"
  pkg_end "${PKG_RESULT}"
done
