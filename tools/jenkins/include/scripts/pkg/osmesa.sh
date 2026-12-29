#!/bin/bash

# Install llvm+osmesa
# Mesa 25.0.7 is the last Mesa release with OSMesa (removed in 25.1): osmesa-install builds it with
# meson (mangled, static, llvmpipe and softpipe drivers), after LLVM 19.1.7, the LLVM of Mesa 25.0's CI.
# Be careful if upgrading: osmesa-install applies important patches.
# The SDK installs osmesa-install's prebuilt archive of that build (OSMESA_ARCHIVE_*: built on
# rockylinux:9 with gcc-toolset-14, as this SDK, from the tarballs below at OSMESA_INSTALL_COMMIT),
# instead of building LLVM and Mesa (about 40 minutes per architecture). OSMESA_FROM_SOURCE=1
# builds both from source instead, as osmesa-install's release does. It is a local build's switch
# (the Dockerfile of linux_sdk.yml doesn't pass it): CI falls back to the source build when the
# default of OSMESA_FROM_SOURCE below is set to 1, which also changes the SDK key. The tarballs and
# the commit stay the corresponding source of either (SOURCES_LIST).
OSMESA_VERSION=25.0.7
OSMESA_TAR="mesa-${OSMESA_VERSION}.tar.xz"
OSMESA_SHA256=592272df3cf01e85e7db300c449df5061092574d099da275d19e97ef0510f8a6
OSMESA_SITE="https://archive.mesa3d.org"
OSMESA_GLU_VERSION=9.0.1 # 9.0.2 doesn't have glu_mangle.h
OSMESA_GLU_TAR="glu-${OSMESA_GLU_VERSION}.tar.gz"
OSMESA_GLU_SHA256=f6f484cfcd51e489afe88031afdea1e173aa652697e4c19ddbcb8260579a10f7
OSMESA_GLU_SITE="https://archive.mesa3d.org/glu"
OSMESA_LLVM_VERSION=19.1.7
# (LLVM 15 and later are built from the llvm-project tarball)
OSMESA_LLVM_TAR="llvm-project-${OSMESA_LLVM_VERSION}.src.tar.xz"
OSMESA_LLVM_SHA256=82401fea7b79d0078043f7598b835284d6650a75b93e64b6f761ea7b63097501
OSMESA_LLVM_SITE="https://github.com/llvm/llvm-project/releases/download/llvmorg-${OSMESA_LLVM_VERSION}"
# osmesa-install.sh, the script that builds LLVM and Mesa: a fixed commit, as the tarballs
OSMESA_INSTALL_GIT=https://github.com/devernay/osmesa-install
OSMESA_INSTALL_COMMIT=0d71274b26e4834226decd532fa7b3e0fef2f206
# The prebuilt archive: the osmesa-install release built from OSMESA_INSTALL_COMMIT (the same
# release as Windows' mingw-w64-osmesa), and the sha256 of its archive for each architecture (from
# the release's SHA256SUMS). Pin the tag and the sha256s, never /releases/latest.
OSMESA_ARCHIVE_TAG=osmesa-mesa-${OSMESA_VERSION}-llvm-${OSMESA_LLVM_VERSION}-r3
OSMESA_ARCHIVE_SITE="${OSMESA_INSTALL_GIT}/releases/download/${OSMESA_ARCHIVE_TAG}"
OSMESA_ARCHIVE_SHA256_X86_64=9168486b6bb23268995dec1e67e409b85d029271520485a0b9ffe555b2dd882d
OSMESA_ARCHIVE_SHA256_AARCH64=cdb62506cb627c4c6f182e8968c39f4718a7f32cb36232428bfe13402ebd0d80
case "${ARCH:-}" in
    x86_64) OSMESA_ARCHIVE_SHA256=$OSMESA_ARCHIVE_SHA256_X86_64 ;;
    aarch64) OSMESA_ARCHIVE_SHA256=$OSMESA_ARCHIVE_SHA256_AARCH64 ;;
    *) OSMESA_ARCHIVE_SHA256="" ;;
esac
OSMESA_ARCHIVE="osmesa-install-${OSMESA_ARCHIVE_TAG}-linux-${ARCH:-}"
# 0: the archive; 1: from source (the default here is what CI builds)
OSMESA_FROM_SOURCE=${OSMESA_FROM_SOURCE:-0}
# Mesa's meson build needs Python 3 with mako and PyYAML (and packaging, installed by meson.sh).
# sha256 of the PyPI wheels, checked by pip --require-hashes (MarkupSafe and PyYAML: the CPython 3.11
# and 3.13 manylinux wheels, for the Pythons of the qt5 and qt6 SDKs, pkg/python3.sh).
OSMESA_MAKO_VERSION=1.4.3
OSMESA_MAKO_WHEEL_SHA256=723296007c870bfd6b3f0c3230dba7198096e5269297ebf5e4eff9e7ffa39d4f
OSMESA_MARKUPSAFE_VERSION=3.0.4 # (required by mako)
OSMESA_MARKUPSAFE_WHEEL_SHA256_X86_64=6da83a088f8ef93b2d483a8232a4dbf4d69d3d8496b568a03c56becac43e1808
OSMESA_MARKUPSAFE_WHEEL_SHA256_AARCH64=849dd2bb0e5e4ab2b71c7191726a4a8d5aa8a610daa584728cbee0b710ddc4ef
OSMESA_MARKUPSAFE_WHEEL_SHA256_CP313_X86_64=434139499bb20b502ed3baa1f169e618f924a97e7a777fea1a49446d80106cf6
OSMESA_MARKUPSAFE_WHEEL_SHA256_CP313_AARCH64=7018d4af1cd272e847aa5917983ab5e83e4f6579f9dbfecd4a79c0ca80b144c2
OSMESA_PYYAML_VERSION=6.0.4
OSMESA_PYYAML_WHEEL_SHA256_X86_64=622aa875fa6533f25fedcffe23079357d65a690d462200afed5d8e9d0e01ebee
OSMESA_PYYAML_WHEEL_SHA256_AARCH64=71bb5b87465d88d1dfc577115af6d435bff9b26f2512936f610c26aa55966028
OSMESA_PYYAML_WHEEL_SHA256_CP313_X86_64=50588147ab2c6a59b5f990a4905db80899a6c2bd197e046a6201f1e67587e794
OSMESA_PYYAML_WHEEL_SHA256_CP313_AARCH64=41b4669c3a8fd5750e594dff59d3e62d40e321fec467b50449603710ed0a68f3
if download_step; then
    # (the tarballs: the source of the archive too, listed but not downloaded for it)
    if [ "${OSMESA_FROM_SOURCE:-}" = "1" ] || [ -n "${SOURCES_LIST:-}" ]; then
        download "$OSMESA_SITE" "$OSMESA_TAR" "$OSMESA_SHA256"
        download "$OSMESA_GLU_SITE" "$OSMESA_GLU_TAR" "$OSMESA_GLU_SHA256"
        download "$OSMESA_LLVM_SITE" "$OSMESA_LLVM_TAR" "$OSMESA_LLVM_SHA256"
    fi
    # (the archive is not a source: SOURCES_LIST lists what it was built from)
    if [ "${OSMESA_FROM_SOURCE:-}" != "1" ] && [ -z "${SOURCES_LIST:-}" ]; then
        [ -n "$OSMESA_ARCHIVE_SHA256" ] || { echo "Error: no osmesa-install archive for ARCH=${ARCH:-unset} (x86_64 or aarch64; or OSMESA_FROM_SOURCE=1)"; exit 1; }
        download "$OSMESA_ARCHIVE_SITE" "$OSMESA_ARCHIVE.tar.xz" "$OSMESA_ARCHIVE_SHA256"
    fi
    sources_list_git "$OSMESA_INSTALL_GIT" "$OSMESA_INSTALL_COMMIT"
fi
if build_step && { force_build || { [ "${REBUILD_OSMESA:-}" = "1" ]; }; }; then
    rm -rf "$SDK_HOME/osmesa" || true
    rm -rf "$SDK_HOME/llvm" || true
fi
# the osmesa-install commit that built them (#2050): a new pin with the same Mesa and LLVM versions
# (a new patch) rebuilds them too; and how they were installed (the archive's name, or "source")
OSMESA_STAMP="$SDK_HOME/osmesa/osmesa-install-commit"
OSMESA_FROM_STAMP="$SDK_HOME/osmesa/osmesa-install-from"
if [ "${OSMESA_FROM_SOURCE:-}" = "1" ]; then OSMESA_FROM=source; else OSMESA_FROM=$OSMESA_ARCHIVE; fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/osmesa/lib/pkgconfig/osmesa.pc" ] || [ "$(cat "$OSMESA_STAMP" 2>/dev/null)" != "$OSMESA_INSTALL_COMMIT" ] || [ "$(cat "$OSMESA_FROM_STAMP" 2>/dev/null)" != "$OSMESA_FROM" ] || [ "$(env PKG_CONFIG_PATH=$SDK_HOME/osmesa/lib/pkgconfig:$PKG_CONFIG_PATH pkg-config --modversion osmesa)" != "$OSMESA_VERSION" ] || [ "$("$SDK_HOME/llvm/bin/llvm-config" --version 2>/dev/null)" != "$OSMESA_LLVM_VERSION" ]; }; }; then
    start_build
    if [ "$OSMESA_FROM" != source ]; then
        rm -rf "${SDK_HOME}/osmesa" "${SDK_HOME}/llvm"
        untar "$SRC_PATH/$OSMESA_ARCHIVE.tar.xz"
        # (untar copied the archive's licenses/ directory, Mesa's, GLU's and LLVM's licences: they
        # go to the step's directory itself)
        mv "$SDK_HOME/share/licenses/osmesa/licenses/"* "$SDK_HOME/share/licenses/osmesa/"
        rmdir "$SDK_HOME/share/licenses/osmesa/licenses"
        # the archive must be the Mesa and LLVM that this script says it is
        grep -qx "Version: ${OSMESA_VERSION}" "$OSMESA_ARCHIVE/osmesa/lib/pkgconfig/osmesa.pc"
        [ "$("$OSMESA_ARCHIVE/llvm/bin/llvm-config" --version)" = "$OSMESA_LLVM_VERSION" ]
        # osmesa/ and llvm/ side by side, as in the archive (osmesa.pc and OSMesaConfig.cmake are
        # relocatable and find LLVM in ../llvm); the libraries to link, in order, for build-plugins.sh:
        # osmesa/link-flags.txt (as in Windows' osmesa package)
        mv "$OSMESA_ARCHIVE/osmesa" "$OSMESA_ARCHIVE/llvm" "${SDK_HOME}/"
        install -m644 "$OSMESA_ARCHIVE/link-flags.txt" "${SDK_HOME}/osmesa/"
        mkdir -p "${SDK_HOME}/share/doc/osmesa"
        install -m644 "$OSMESA_ARCHIVE/README.txt" "$OSMESA_ARCHIVE/link-flags.txt" "${SDK_HOME}/share/doc/osmesa/"
        rm -rf "$OSMESA_ARCHIVE"
    else
        OSMESA_OLD_STAMP=$(cat "$OSMESA_STAMP" 2>/dev/null || true)
        OSMESA_OLD_FROM=$(cat "$OSMESA_FROM_STAMP" 2>/dev/null || true)
        # (no files left from another Mesa version, e.g. Mesa 18's libGL and gl.pc)
        rm -rf "${SDK_HOME}/osmesa"
        mkdir -p "${SDK_HOME}/osmesa"
        LLVM_BUILD=0
        # (LLVM too, for another osmesa-install commit: it builds LLVM, and its patches may have changed;
        # and when the archive installed it, from source means LLVM too; no stamp: an SDK built
        # from source before the archive)
        if [ "$OSMESA_OLD_STAMP" != "$OSMESA_INSTALL_COMMIT" ] || [ "${OSMESA_OLD_FROM:-source}" != source ] || [ ! -s "$SDK_HOME/llvm/bin/llvm-config" ] || [ "$($SDK_HOME/llvm/bin/llvm-config --version)" != "$OSMESA_LLVM_VERSION" ]; then
            LLVM_BUILD=1
            # (nor from another LLVM version)
            rm -rf "${SDK_HOME}/llvm"
            mkdir -p "${SDK_HOME}/llvm"
        fi
        printf 'mako==%s --hash=sha256:%s\nmarkupsafe==%s --hash=sha256:%s --hash=sha256:%s --hash=sha256:%s --hash=sha256:%s\npyyaml==%s --hash=sha256:%s --hash=sha256:%s --hash=sha256:%s --hash=sha256:%s\n' \
            "$OSMESA_MAKO_VERSION" "$OSMESA_MAKO_WHEEL_SHA256" \
            "$OSMESA_MARKUPSAFE_VERSION" "$OSMESA_MARKUPSAFE_WHEEL_SHA256_X86_64" "$OSMESA_MARKUPSAFE_WHEEL_SHA256_AARCH64" \
            "$OSMESA_MARKUPSAFE_WHEEL_SHA256_CP313_X86_64" "$OSMESA_MARKUPSAFE_WHEEL_SHA256_CP313_AARCH64" \
            "$OSMESA_PYYAML_VERSION" "$OSMESA_PYYAML_WHEEL_SHA256_X86_64" "$OSMESA_PYYAML_WHEEL_SHA256_AARCH64" \
            "$OSMESA_PYYAML_WHEEL_SHA256_CP313_X86_64" "$OSMESA_PYYAML_WHEEL_SHA256_CP313_AARCH64" > osmesa-requirements.txt
        ${SDK_HOME}/bin/pip${PY3_VERSION_SHORT} install --require-hashes --only-binary :all: -r osmesa-requirements.txt
        rm osmesa-requirements.txt
        git_clone_commit "$OSMESA_INSTALL_GIT" "$OSMESA_INSTALL_COMMIT"
        pushd osmesa-install
        mkdir build
        pushd build
        cp "$SRC_PATH/$OSMESA_TAR" .
        cp "$SRC_PATH/$OSMESA_GLU_TAR" .
        if [ "$LLVM_BUILD" = 1 ]; then
           cp "$SRC_PATH/$OSMESA_LLVM_TAR" .
        fi
        # meson and ninja are the SDK's (meson.sh, ninja.sh). -O3: osmesa-install's default, which CFLAGS
        # would otherwise replace (for GLU; Mesa and LLVM use their release build types).
        env BUILD_OSDEMO=0 CFLAGS="-O3 -fPIC ${GCC14_CFLAGS:-}" CXXFLAGS="-O3 -fPIC" OSMESA_DRIVER=3 OSMESA_PREFIX="${SDK_HOME}/osmesa" OSMESA_VERSION="$OSMESA_VERSION" LLVM_PREFIX="${SDK_HOME}/llvm" LLVM_VERSION="$OSMESA_LLVM_VERSION" MKJOBS="${MKJOBS}" LLVM_BUILD="$LLVM_BUILD" PYTHON="${SDK_HOME}/bin/python${PY3_VERSION_SHORT}" ../osmesa-install.sh
        popd
        popd
        rm -rf osmesa-install
    fi
    # Mesa links libdrm and lm-sensors when it finds them (pkg-config, system library directories):
    # the static library would then need system libraries that the bundle doesn't have.
    if nm -u "$SDK_HOME/osmesa/lib/libMangledOSMesa32.a" | grep -qE ' U (drm|sensors_)'; then
        echo "Error: $SDK_HOME/osmesa/lib/libMangledOSMesa32.a uses libdrm or lm-sensors"
        exit 1
    fi
    echo "$OSMESA_INSTALL_COMMIT" > "$OSMESA_STAMP"
    echo "$OSMESA_FROM" > "$OSMESA_FROM_STAMP"
    end_build
fi
