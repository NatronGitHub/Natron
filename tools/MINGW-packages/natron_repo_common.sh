
REPO_DIR=
REPO_DB_FILENAME=natron.db.tar.gz

NATRON_REPO_ADDED=0
natron_repo_add_to_pacman_conf() {
  if [[ -z ${REPO_DIR} ]]; then
    echo "Repo directory not specified. natron_repo_init must be called before this function."
    exit 1
  fi

  if [[ ${NATRON_REPO_ADDED} -ne 1 ]]; then
    if ! (grep -q 'NATRON_REPO_START' /etc/pacman.conf); then
      echo "Adding natron repository to /etc/pacman.conf"
      echo -e "#NATRON_REPO_START\n[natron]\nSigLevel = Optional TrustAll\nServer = file://${REPO_DIR}/\n#NATRON_REPO_END" >> /etc/pacman.conf

      # Refresh repositories so that the natron packages become available.
      pacman -Sy
    fi
    NATRON_REPO_ADDED=1
  fi
  return 0
}


natron_repo_remove_from_pacman_conf() {
  if (grep -q 'NATRON_REPO_START' /etc/pacman.conf); then
    echo "Removing natron repository from /etc/pacman.conf"
    sed -i -e '/^#NATRON_REPO_START/,/^#NATRON_REPO_END/{d}' /etc/pacman.conf
  fi
}

natron_repo_init() {
  if [[ -z $1 ]]; then
    echo "Repo directory not specified."
    exit 1
  fi

  if [[ -e $1 && ! -d $1 ]]; then
    echo "$1 is not a directory."
    exit 1
  fi

  REPO_DIR=$1
  if [[ ! -d ${REPO_DIR} ]]; then
    mkdir ${REPO_DIR}
  elif [[ -e "${REPO_DIR}/${REPO_DB_FILENAME}" ]]; then
    # Already have a repo database so add the repo to pacman.conf early.
    natron_repo_add_to_pacman_conf
  fi
}

natron_repo_cleanup() {
  natron_repo_remove_from_pacman_conf
}

natron_repo_add_package() {
  if [[ -z ${REPO_DIR} ]]; then
    echo "Repo directory not specified. natron_repo_init must be called before this function."
    exit 1
  fi

  local pkg_file=$1
  cp "${pkg_file}" "${REPO_DIR}"
  # In a subshell, so that the caller stays in its package directory.
  (cd "${REPO_DIR}" && repo-add -n -p "${REPO_DB_FILENAME}" "$(basename "${pkg_file}")")

  # If the natron repository hasn't been added to pacman.conf yet, do it
  # now since we should now have a valid database with at least one package
  # in it.
  if [[ ${NATRON_REPO_ADDED} -ne 1 ]]; then
    natron_repo_add_to_pacman_conf
  else
    # Sync so that the new packages are available to package builds that follow.
    pacman -Sy
  fi
}

# Natron packages with the same name as an MSYS2 package, which they replace
# (e.g. a backported fix that MSYS2 doesn't ship yet). pacman takes a package
# from the first repository in pacman.conf that has it, without comparing
# versions, and [natron] comes after the MSYS2 repositories: neither
# "pacman -S <deps>" nor "pacman -Syu" would ever pick these. Install them
# explicitly, as natron/<package>, but only if they are newer than MSYS2's, so
# that an MSYS2 rebuild or update with the fix wins automatically (and the
# Natron package should then be removed from tools/MINGW-packages).
# Also natron_boost-libs and natron_boost: an older version of MSYS2's boost-libs and boost (the
# VFX Reference Platform's Boost 1.91, mingw-w64-boost), under their own names, with provides and
# conflicts on MSYS2's: installed explicitly too, MSYS2's installed packages that they conflict
# with removed first (natron_repo_remove_conflicts), -libs first, before anything pulls in
# MSYS2's boost.
# Names without ${MINGW_PACKAGE_PREFIX}-.
# A package that is not built for the current environment (qt5-base: CLANGARM64 only) is not in
# its [natron] repository, and is skipped.
NATRON_REPO_OVERRIDES="
freetype
qt5-base
libultrahdr
x265
natron_boost-libs
natron_boost
openjpeg2
libsndfile
librsvg
poppler
"
# Overrides whose fix must not be lost: if MSYS2's package is not older than
# Natron's, natron_repo_install_overrides fails instead of keeping MSYS2's, until
# someone has checked that MSYS2's has the fix (and deleted the Natron package).
# qt5-base: without the QMutex fix of #1453, a render thread can hang on ARM64 (#1451).
# libultrahdr: MSYS2's is built with OpenGL ES, and would bring ANGLE's libEGL.dll and
# libGLESv2.dll into the installers; MSYS2 won't change that, so rebase Natron's instead.
# x265: MSYS2's is built without ENABLE_ALPHA, and FFmpeg's libx265 then can't write HEVC with
# alpha (#2933): rebase Natron's instead.
# openjpeg2, libsndfile: CVE fixes that no release has yet; an MSYS2 rebuild of the same release
# would drop them.
# librsvg: built from Natron's archive of its Rust crates, which are part of the DLL's source and
# are not in MSYS2's source package; rebase Natron's, with a new archive.
# poppler: built without the NSS backend of PDF signatures, which MSYS2's has; an MSYS2 rebuild
# would bring NSS and NSPR back into the packages: rebase Natron's instead.
NATRON_REPO_OVERRIDES_REQUIRED="
qt5-base
libultrahdr
x265
openjpeg2
libsndfile
librsvg
poppler
"
# Overrides that only the qt5 flavour installs (SDK_FLAVOUR, default qt5; the repository has the
# packages of both, natron-build-deps-qt5 and natron-build-deps-qt6): the Qt 6 builds (RB-2.7)
# use MSYS2's qt6-base, which needs no Natron fix (it uses WaitOnAddress), and no Qt 5.
NATRON_REPO_OVERRIDES_QT5="
qt5-base
"

# Packages that the SDK (natron-build-deps-qt5 or -qt6 installed) must not have, names without
# ${MINGW_PACKAGE_PREFIX}-: poppler's PDF-signature backends (NSS and NSPR, GPGME and its
# libassuan and libgpg-error; Natron's poppler has neither, so they would come from MSYS2's),
# Qt SVG and the Qt image formats (Qt 5's qt5-svg and
# qt5-imageformats, Qt 6's qt6-svg and qt6-imageformats: Natron uses neither, and
# tools/jenkins/qt-modules.sh leaves them out of the packages), and firebird (only qt5-base's own build uses it, for a SQL driver that the packages
# leave out). natron_sdk_no_unwanted_packages fails if one is installed, so that a new dependency
# on it shows.
NATRON_SDK_UNWANTED="
nss
nspr
gpgme
libassuan
libgpg-error
qt5-svg
qt5-imageformats
qt6-svg
qt6-imageformats
firebird
"

# natron_sdk_no_unwanted_packages: fail, naming them, if packages of NATRON_SDK_UNWANTED are
# installed (run after installing natron-build-deps-${SDK_FLAVOUR})
natron_sdk_no_unwanted_packages() {
  local name found=""
  for name in ${NATRON_SDK_UNWANTED}; do
    if pacman -Q "${MINGW_PACKAGE_PREFIX}-${name}" > /dev/null 2>&1; then
      found+=" ${MINGW_PACKAGE_PREFIX}-${name}"
    fi
  done
  if [[ -n ${found} ]]; then
    echo "::error::packages that the SDK must not have are installed:${found} (pacman -Qi shows what requires them; natron_repo_common.sh, NATRON_SDK_UNWANTED)"
    return 1
  fi
  return 0
}

# natron_repo_overrides: the NATRON_REPO_OVERRIDES of the flavour, one per line
natron_repo_overrides() {
  local name
  for name in ${NATRON_REPO_OVERRIDES}; do
    if [[ ${SDK_FLAVOUR:-qt5} != qt5 && " ${NATRON_REPO_OVERRIDES_QT5//$'\n'/ } " == *" ${name} "* ]]; then
      continue
    fi
    echo "${name}"
  done
}

# natron_pacman_field FIELD: the words of FIELD ("Conflicts With", "Required By") in the
# "pacman -Si/-Qi" output on stdin (run with LC_ALL=C: the field names are translated), with its
# continuation lines; nothing for "None"
natron_pacman_field() {
  awk -v f="$1" '
    $0 ~ "^" f " *:" { on = 1; sub(/^[^:]*: */, ""); print; next }
    on && /^[A-Za-z][A-Za-z ]* *: / { on = 0 }
    on { print }
  ' | tr -s '[:blank:]' '\n' | sed -e 's/[<>=].*//' | grep -v -x -e None -e '' || true
}

# natron_repo_conflicts PKG: the installed packages that natron/PKG conflicts with (natron_boost:
# MSYS2's boost), under exactly those names; not PKG itself, which provides the conflicting name
natron_repo_conflicts() {
  local pkg=$1 c installed
  for c in $(LC_ALL=C pacman -Si "natron/${pkg}" 2>/dev/null | natron_pacman_field 'Conflicts With'); do
    if [[ ${c} == "${pkg}" ]]; then
      continue
    fi
    installed=$(pacman -Qq "${c}" 2>/dev/null) || continue
    if [[ ${installed} == "${c}" ]]; then
      echo "${c}"
    fi
  done
}

# natron_repo_check_conflicts PKG...: fails if a package other than Natron's and the ones that the
# overrides replace requires a package that one of natron/PKG... replaces: built against MSYS2's
# version (newer Boost DLLs under the same names), it would load Natron's. Run on every override
# before any removal, so that a refusal leaves the installation as it was.
natron_repo_check_conflicts() {
  local pkg c name replaced="" users others rc=0
  for name in $(natron_repo_overrides); do
    replaced+=" $(LC_ALL=C pacman -Si "natron/${MINGW_PACKAGE_PREFIX}-${name}" 2>/dev/null | natron_pacman_field 'Conflicts With' | tr '\n' ' ')"
  done
  for pkg in "$@"; do
    for c in $(natron_repo_conflicts "${pkg}"); do
      users=$(LC_ALL=C pacman -Qi "${c}" 2>/dev/null | natron_pacman_field 'Required By')
      others=""
      for name in ${users}; do
        if [[ " ${replaced} " != *" ${name} "* && ${name} != "${MINGW_PACKAGE_PREFIX}-natron"[_-]* ]]; then
          others+=" ${name}"
        fi
      done
      if [[ -n ${others} ]]; then
        echo "::error::natron/${pkg} replaces ${c}, which${others} require: built against ${c}, they would load natron/${pkg}'s older libraries under the same names. Uninstall them, or use a separate MSYS2 installation for Natron"
        rc=1
      fi
    done
  done
  return ${rc}
}

# natron_repo_remove_conflicts PKG: uninstall the installed packages that natron/PKG conflicts
# with, without their dependants, which PKG's provides satisfy: "pacman -S --noconfirm" refuses a
# conflict. natron_repo_check_conflicts has checked them first.
natron_repo_remove_conflicts() {
  local pkg=$1 c
  for c in $(natron_repo_conflicts "${pkg}"); do
    echo "Removing ${c}, which natron/${pkg} replaces ..."
    pacman -Rdd --noconfirm "${c}" || return 1
  done
  return 0
}

# natron_repo_install_overrides: install the overrides that are newer than MSYS2's (or that MSYS2
# doesn't have). It checks them all first (versions, then natron_repo_check_conflicts), so that a
# refusal removes nothing, then removes each one's conflicts and installs it, -libs first.
natron_repo_install_overrides() {
  local msys_repo="${MSYSTEM,,}"
  local name pkg natron_ver msys_ver
  local -a todo=()
  for name in $(natron_repo_overrides); do
    pkg="${MINGW_PACKAGE_PREFIX}-${name}"
    natron_ver=$(pacman -Sl natron 2>/dev/null | awk -v p="${pkg}" '$2 == p {print $3}')
    if [[ -z ${natron_ver} ]]; then
      continue
    fi
    msys_ver=$(pacman -Sl "${msys_repo}" 2>/dev/null | awk -v p="${pkg}" '$2 == p {print $3}')
    if [[ -n ${msys_ver} && $(vercmp "${natron_ver}" "${msys_ver}") -le 0 ]]; then
      # GitHub Actions annotations (plain lines elsewhere), so that this is not lost in the log
      if [[ " ${NATRON_REPO_OVERRIDES_REQUIRED//$'\n'/ } " == *" ${name} "* ]]; then
        echo "::error::${msys_repo}/${pkg} ${msys_ver} is not older than natron/${pkg} ${natron_ver}, which has a fix that must not be lost: check that MSYS2's has it, then delete tools/MINGW-packages/mingw-w64-${name} (README.md, \"Packages that replace MSYS2's\"), or rebase Natron's on MSYS2's new PKGBUILD (librsvg: always rebase it, with a new vendor archive: its crates are not in MSYS2's source package)"
        return 1
      fi
      echo "::warning::${msys_repo}/${pkg} ${msys_ver} is not older than natron/${pkg} ${natron_ver}: keeping MSYS2's. If it has the fix, delete tools/MINGW-packages/mingw-w64-${name}."
      continue
    fi
    echo "Installing natron/${pkg} ${natron_ver} (${msys_repo} has ${msys_ver:-none}) ..."
    todo+=("${pkg}")
  done
  if [[ ${#todo[@]} -eq 0 ]]; then
    return 0
  fi
  natron_repo_check_conflicts "${todo[@]}" || return 1
  for pkg in "${todo[@]}"; do
    natron_repo_remove_conflicts "${pkg}" || return 1
    pacman -S --needed --noconfirm "natron/${pkg}" || return 1
  done
  return 0
}
