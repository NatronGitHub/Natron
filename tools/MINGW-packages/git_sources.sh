#!/bin/bash
# The git sources of Natron's MSYS2 packages that makepkg could not clone, put in place before
# makepkg's second try (build_natron_package_repo.sh sources this file). invent.kde.org answers 403
# to GitHub's runners, and qt5-base (CLANGARM64) clones qtbase from it. Two places, tried in turn:
# MSYS2's source package of the same version, for a package that replaces MSYS2's at MSYS2's version
# (seed_git_sources_from_msys2), and a copy of makepkg's clone on Natron's SDK source mirror, listed
# with its sha256 in git_sources_mirror.txt (seed_git_sources_from_mirror). Either way, makepkg
# then checks out the commit that the PKGBUILD pins and checks the PKGBUILD's sha256 of it, and the
# PKGBUILD's URL stays the source of record. Tested by .github/workflows/git_sources_test.sh.
# Needs MAKEPKG_CONF_NATRON (makepkg_srcdest) and the package's directory as the current one.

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
# PKGBUILD, a pkgrel with a decimal part, e.g. 4.1 for MSYS2's 4). The source package is checked
# against MSYS2's signature (msys2_verify_sig, the keyring that pacman uses), from repo.msys2.org or
# from mirror.msys2.org. It holds makepkg's own bare clone of each git source (makepkg
# --allsource), which seed_git_clone puts in place. The PKGBUILD, its source URLs and its
# sha256sums are unchanged, and so are the SOURCES.txt that source-archive.sh writes.
seed_git_sources_from_msys2() {
  local srcinfo pkgbase pkgver pkgrel epoch srcpkg srcdest tmp s url name dest mirror got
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
    git_source_clone_name "${s}" || continue
    name=${GIT_SOURCE_NAME} url=${GIT_SOURCE_URL}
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
    # (the clone only: seed_git_clone replaces its config and hooks before git runs in it)
    if ! { zstd -dcq "${tmp}/${srcpkg}" | tar -xf - -C "${tmp}" "${pkgbase}/${name}"; }; then
      echo "${srcpkg} has no git clone ${name}."
      rm -rf "${tmp}"
      return 1
    fi
    seed_git_clone "${tmp}/${pkgbase}/${name}" "${dest}" "${url}" "MSYS2's ${srcpkg}" || { rm -rf "${tmp}"; return 1; }
  done < <(awk '$1 == "source" {print $3}' <<< "${srcinfo}")
  [[ -z ${tmp} ]] || rm -rf "${tmp}"
}

# The SDK source mirror (Documentation/source/maintainers/sdk-source-mirror.rst), where
# seed_git_sources_from_mirror finds the copies of makepkg's clones, and their list
NATRON_GIT_SOURCES_MIRROR=${NATRON_GIT_SOURCES_MIRROR:-https://downloads.sourceforge.net/project/natron/Third_Party/Sources}
NATRON_GIT_SOURCES_LIST=${NATRON_GIT_SOURCES_LIST:-$(dirname "${BASH_SOURCE[0]}")/git_sources_mirror.txt}

# seed_git_sources_from_mirror: in the current package directory, put the git sources that
# makepkg could not clone in place from the SDK source mirror, for each one that
# git_sources_mirror.txt lists ("<pkgbase> <name> <commit> <sha256>": the PKGBUILD's pkgbase, the
# name of makepkg's clone, the commit that the PKGBUILD pins, and the sha256 of the mirror's
# MSYS2-natron/<pkgbase>/<name>-<commit>.git.tar.xz). That file is a tar of makepkg's bare clone
# (<name>/, which may be shallow: the pinned commit and its tree), checked against its sha256 before
# it is unpacked; seed_git_clone puts it in place. A git source that the list doesn't name, or with
# another commit, is left to makepkg.
seed_git_sources_from_mirror() {
  local srcinfo pkgbase srcdest tmp s url name dest ref sha file got
  srcinfo=$(makepkg --printsrcinfo) || return 1
  pkgbase=$(awk '$1 == "pkgbase" {print $3; exit}' <<< "${srcinfo}")
  srcdest=$(makepkg_srcdest)
  while read -r s; do
    git_source_clone_name "${s}" || continue
    name=${GIT_SOURCE_NAME} url=${GIT_SOURCE_URL}
    dest="${srcdest}/${name}"
    if [[ -d ${dest} && -n $(ls -A "${dest}") ]]; then
      continue
    fi
    ref=$(sed -n -E 's/.*#commit=//p' <<< "${url}")
    [[ -n ${ref} ]] || continue
    sha=$(awk -v b="${pkgbase}" -v n="${name}" -v c="${ref}" \
            '$1 !~ /^#/ && $1 == b && $2 == n && $3 == c {print $4; exit}' "${NATRON_GIT_SOURCES_LIST}" 2> /dev/null)
    [[ -n ${sha} ]] || continue
    file="MSYS2-natron/${pkgbase}/${name}-${ref}.git.tar.xz"
    tmp=$(mktemp -d) || return 1
    echo "Fetching ${file} from the SDK source mirror for the git source ${name} ..."
    got=
    if curl -fsSL --retry 3 --connect-timeout 30 --speed-limit 10000 --speed-time 120 \
         -o "${tmp}/clone.tar.xz" "${NATRON_GIT_SOURCES_MIRROR}/${file}"; then
      if [[ $(sha256sum < "${tmp}/clone.tar.xz" | awk '{print $1}') == "${sha}" ]]; then
        got=1
      else
        echo "::warning::${file}: not the sha256 of git_sources_mirror.txt (${sha}): not used."
      fi
    fi
    # (the clone only: seed_git_clone replaces its config and hooks before git runs in it)
    if [[ -z ${got} ]] || ! { xz -dcq "${tmp}/clone.tar.xz" | tar -xf - -C "${tmp}" "${name}"; }; then
      echo "No usable ${file} on the SDK source mirror."
      rm -rf "${tmp}"
      return 1
    fi
    seed_git_clone "${tmp}/${name}" "${dest}" "${url}" "the SDK source mirror's ${file}" || { rm -rf "${tmp}"; return 1; }
    rm -rf "${tmp}"
  done < <(awk '$1 == "source" {print $3}' <<< "${srcinfo}")
}

# git_source_clone_name SOURCE: for a makepkg source "[name::]git+URL[#commit=...]", sets
# GIT_SOURCE_URL (URL, with its fragment) and GIT_SOURCE_NAME (makepkg's clone: <name>, else the
# URL's last component without .git); fails for a source that isn't git
git_source_clone_name() {
  local s=$1 url
  url=${s#*::}
  [[ ${url} == git+* ]] || return 1
  url=${url#git+}
  GIT_SOURCE_URL=${url}
  if [[ ${s} == *::* ]]; then
    GIT_SOURCE_NAME=${s%%::*}
  else
    GIT_SOURCE_NAME=${url%%#*}
    GIT_SOURCE_NAME=${GIT_SOURCE_NAME##*/}
    GIT_SOURCE_NAME=${GIT_SOURCE_NAME%.git}
  fi
}

# seed_git_clone REPO DEST URL FROM: makes the bare clone REPO, unpacked from FROM (which the
# messages name), makepkg's clone DEST of the git source URL ("<url>[#commit=...]"). Refused if it
# isn't a plain bare clone or lacks the pinned commit; its hooks and alternates are removed and its
# config is replaced by makepkg's (only its origin) before git runs in it.
seed_git_clone() {
  local repo=$1 dest=$2 url=$3 from=$4 s ref
  if [[ ! -f ${repo}/HEAD || ! -d ${repo}/objects || ! -d ${repo}/refs ]]; then
    echo "${from} has no git clone ${repo##*/}."
    return 1
  fi
  # (not makepkg's plain mirror clone: a .git file or commondir points git at another
  # repository, and a symlink would take the config write below out of tmp)
  if [[ -e ${repo}/.git || -L ${repo}/.git || -e ${repo}/commondir || -L ${repo}/commondir ||
        -n $(find "${repo}" -type l -print -quit) ]]; then
    echo "::warning::${from}'s clone ${repo##*/} has a .git, a commondir or a symlink: not used."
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
    echo "${from}'s clone ${repo##*/} lacks commit ${ref}."
    return 1
  fi
  # (an empty directory: replaced; mv would move the clone into it)
  if [[ -d ${dest} ]]; then rmdir "${dest}" || return 1; fi
  mv "${repo}" "${dest}" || return 1
  echo "::warning::Took the git clone ${repo##*/} from ${from}: ${url%%#*} could not be cloned."
}
