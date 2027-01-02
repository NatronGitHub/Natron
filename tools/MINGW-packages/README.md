# Natron Windows SDK

The following are instructions for installing and using the Natron SDK on Windows.

# Setup MSYS2

Download the latest installer from [msys2.org](https://www.msys2.org/).

Natron builds in MSYS2's **UCRT64** environment, MSYS2's default. After installation start ``C:\msys64\ucrt64.exe``. (The older MINGW64 environment is legacy, and MSYS2 no longer provides some of Natron's dependencies there, such as PySide2, OpenColorIO and OpenImageIO.)

```
pacman -Syu
pacman -S git
git clone https://github.com/NatronGitHub/Natron
cd Natron/tools/MINGW-packages
```

## Required packages

Most dependencies come from MSYS2 itself. A few are Natron's own builds, because Natron needs a pinned version, Natron patches, or a licence variant that MSYS2 doesn't provide (see "The package repository" below). The `natron-build-deps-qt5` (or `-qt6`) meta-package from Natron's package repository installs everything.

To build Natron's packages and install them locally (this takes a few hours):

```
./build_natron_package_repo.sh ~/natron_repo
pacman -S ${MINGW_PACKAGE_PREFIX}-natron-build-deps-qt5
```

To rebuild a single package:

```
cd mingw-w64-PACKAGE
../makepkg.sh
pacman -U ${MINGW_PACKAGE_PREFIX}-*-any.pkg.tar.*
```

# Setup a development environment (Qt Creator)

Qt Creator builds Natron with CMake, as in [INSTALL_WINDOWS.md](../../INSTALL_WINDOWS.md#build). Install the build dependencies listed there (or `${MINGW_PACKAGE_PREFIX}-natron-build-deps-qt5`), plus the debugger:

```
pacman -S --needed ${MINGW_PACKAGE_PREFIX}-gdb
```

Start Qt Creator and go to ``Tools`` => ``Options`` => ``Kits``. *It's recommended to click ``Apply`` after adding each item.*

* ``Debuggers``: add ``C:\msys64\ucrt64\bin\gdb.exe`` (``Name``: ``UCRT64 GDB``).
* ``Compilers``: add ``MinGW`` => ``C`` with ``C:\msys64\ucrt64\bin\gcc.exe`` (``UCRT64 C``), and ``MinGW`` => ``C++`` with ``C:\msys64\ucrt64\bin\g++.exe`` (``UCRT64 C++``).
* ``Qt Versions``: add ``C:\msys64\ucrt64\bin\qmake-qt5.exe`` (``UCRT64 Qt 5``). Qt Creator only uses it to locate Qt: MSYS2 renamed Qt 5's `qmake.exe` to `qmake-qt5.exe`, and the unsuffixed `qmake.exe` belongs to Qt 6.
* ``CMake``: add ``C:\msys64\ucrt64\bin\cmake.exe`` (``UCRT64 CMake``).
* ``Kits``: add a kit named ``Natron UCRT64`` with the C and C++ compilers, the debugger, the Qt version and the CMake tool above, and the ``Ninja`` CMake generator.

## Project

Clone the Natron source in the MSYS2 UCRT64 shell, and download the OpenColorIO configs (the version that the branch selects, as in the CI):

```
git clone https://github.com/NatronGitHub/Natron
cd Natron
git submodule update --init --recursive
.github/workflows/download_test_data.sh ocio OpenColorIO-Configs
```

Then open ``CMakeLists.txt`` from the Natron source folder in Qt Creator and select the ``Natron UCRT64`` kit. Under ``Projects`` => ``Natron UCRT64`` => ``Run`` => ``Environment``, add ``PYTHONHOME`` with the value ``C:\msys64\ucrt64``, and ``PYTHONLEGACYWINDOWSDLLLOADING`` with the value ``1`` (MSYS2's Python otherwise ignores ``PATH`` when it loads its DLLs, see #1147). Natron also needs ``C:\msys64\ucrt64\bin`` in ``PATH`` to find its DLLs.

You should now be able to build and run release and debug versions of Natron directly from Qt Creator. CMake options such as `-DNATRON_BUILD_TESTS=OFF` go in ``Projects`` => ``Build`` => ``CMake``.

# Setup a CI environment

The per-PR Windows CI (`.github/workflows/ci.yml`) builds Natron with CMake in UCRT64 from stock MSYS2 packages, and runs the unit tests with openfx-io's UCRT64 test build. To reproduce it locally, follow [Build](../../INSTALL_WINDOWS.md#build) in INSTALL_WINDOWS.md. It doesn't need Natron's package repository.

The release installer (`.github/workflows/build_installer.yml`, which runs `tools/jenkins/launchBuildMain.sh`; weekly on Sunday on the default branch, on demand and for `v*` tags, see "The weekly installer build" below) is built in UCRT64 too, with CMake (step 5 of #1133). The scripts in `tools/jenkins` take their paths, package names and architecture from the MSYS2 environment (`MINGW_PREFIX`, `MINGW_PACKAGE_PREFIX`, `MSYSTEM_CARCH`), never from `uname -m`, so that the same scripts can build for CLANGARM64 (#1494). Don't follow older instructions that set `MSYSTEM=MINGW64`.

The bundled DLLs are not listed by hand: `tools/jenkins/genDllVersions.sh` reads the import tables of the shipped binaries, Qt plug-ins and Python modules with `ntldd`, and bundles their dependency closure (the toolchain runtime included: libstdc++, libgcc_s and libgomp on UCRT64; libc++, libunwind and libomp on clang). Its report, `<installer>-dlls.txt` in the build archive, lists each DLL and where it comes from. A COMMERCIAL build fails if a GPL library would be bundled. `build_installer.yml` compares the file list and the DLLs of the new portable zip with the 2.6.0-alpha1 installer (the `compare-<installer>` artifact and the job summary).

A local installer build runs the same command as `build_installer.yml`, from `tools/jenkins` in a UCRT64 shell with `${MINGW_PACKAGE_PREFIX}-natron-build-deps-qt5` installed (see `install_natron_pacman_repo.sh` and "The package repository" below), and Inno Setup 6 or later in `Program Files` (`choco install innosetup`, or the installer from [jrsoftware.org](https://jrsoftware.org/isinfo.php)): its `ISCC.exe` compiles `tools/jenkins/include/natron-setup/Natron.iss` into `<name>-Setup.exe`:

```
mkdir -p $HOME/natron-build
WORKSPACE=$HOME/natron-build BUILD_NAME=natron BUILD_NUMBER=1 BITS=64 NATRON_LICENSE=GPL \
  GIT_URL=https://github.com/NatronGitHub/Natron.git GIT_URL_IS_NATRON=1 SNAPSHOT_BRANCH=RB-2.6 \
  QT_VERSION_MAJOR=5 NOUPDATE=1 MKJOBS=$(nproc) UNIT_TESTS=true \
  ./launchBuildMain.sh
```

The result goes to `$WORKSPACE/builds_archive`. See `launchBuildMain.sh` for the other options.


## The package repository

The Windows installer builds (`.github/workflows/build_installer.yml`) don't build the Natron packages (`mingw-w64-natron_*`, listed in `build_natron_package_repo.sh`) themselves. `.github/workflows/install_natron_pacman_repo.sh` downloads a prebuilt pacman repository, `natron_package_repo-<version>.zip`, from the `windows-mingw-package-repo` release, where `<version>` is the content of `windows_pacman_repo_version.txt` (`YYYYMMDD-N`).

The zip is looked up in this order:

1. the release of the repository the workflow runs from (`${GITHUB_SERVER_URL}/${GITHUB_REPOSITORY}`), so that a fork can publish its own rebuilt packages;
2. the upstream release, `https://github.com/NatronGitHub/Natron/releases/download/windows-mingw-package-repo/` (tried only once when the workflow runs on NatronGitHub/Natron).

A manual run of `build_installer.yml` can instead use the `natron_package_repo-<version>` artifact of a "Build pacman repo" run (input `pacman_repo_run_id`): the script then uses the repository that is already there. The repository of another MSYS2 environment than UCRT64 would be `natron_package_repo-<msystem>-<version>.zip` (e.g. `clangarm64`).

Each zip is checked against the `<zip>.sha256` next to it on the release (the checksum that `sdk_release.sh` uploads with it). A download that fails, that has no `.sha256`, whose sha256 differs from it, or that isn't a valid zip, is removed before trying the next location. The `.sha256` guards against a corrupt or truncated download and a zip replaced without its checksum, not against a zip republished with a new `.sha256`. If no zip is found, `build_installer.yml` fails at once (it sets `NATRON_REPO_NO_LOCAL_BUILD=1`), with an error that names the zip (missing, or without a matching `.sha256`). Elsewhere (a local run of the script), the script builds the whole repository locally with `build_natron_package_repo.sh`, which takes hours.

One repository serves both SDK flavours: the qt5 builds of RB-2.6 (`natron-build-deps-qt5`: Qt 5, with Natron's `qt5-base` on CLANGARM64, and Natron's Python 3.13 with the PySide2 and Shiboken2 built for it) and the Qt 6 builds of RB-2.7 (`natron-build-deps-qt6`: MSYS2's `qt6-base` and `pyside6`, with the Qt modules that it depends on, which need no Natron patch, so the repository has no Qt 6 package of its own). The other Natron packages don't depend on Qt, and are the same for both. `install_natron_pacman_repo.sh` installs the replacements of MSYS2's packages (below) of one flavour, `SDK_FLAVOUR` (`qt5`, the default, or `qt6`, which leaves out `qt5-base`). MSYS2 follows the newest releases: its Qt 6 and PySide6 (6.12) are those of the macOS and Linux Qt 6 SDKs, and its Python (3.14) is newer than theirs (3.13, the VFX Reference Platform CY2027's).

`build_natron_package_repo.sh` downloads and verifies each package's sources (`makepkg --verifysource`) before building it, and retries that step once: the ffmpeg.org download times out from time to time. A build failure is not retried.

### Which packages Natron builds

The repository is built in MSYS2 UCRT64, and in CLANGARM64 for Windows on ARM64 (#1494, see "Windows on ARM64" below) (`build_pacman_repo.yml`, `build_natron_package_repo.sh`, which take the environment from the calling shell: `$MSYSTEM`, `$MINGW_PREFIX`, `$MINGW_PACKAGE_PREFIX`, and skip the packages whose `mingw_arch` doesn't list it). It contains only what MSYS2 doesn't provide in the form Natron and its plug-ins need:

| Package | Why Natron builds it |
|---|---|
| `freetype` 2.15.0-1.2 | MSYS2's FreeType 2.15.0-1 with the upstream fix [05f343a](https://gitlab.freedesktop.org/freetype/freetype/-/commit/05f343a) ("Fix macros", not in a release yet). FreeType 2.15.0 defines `ULABS( a )` without parentheses, so `FT_Set_Transform` resets a y flip combined with a rotation within about 1.8° of 45°, 135°, 225° or 315° to the identity, and rotated text comes out unrotated in openfx-arena's Text (#1287). It replaces MSYS2's package, see "Packages that replace MSYS2's" below. macOS has the same backport in `tools/MacPorts/print/freetype` (#1286). |
| `qt5-base` 5.15.19+kde+r97-1 (CLANGARM64 only) | MSYS2's qt5-base, moved from KDE `kde/5.15` fbed962c31 (r96) to 46aa583579 (r97), the [KDE Qt5 Patch Collection](https://community.kde.org/Qt5PatchCollection) commit that the MacPorts overlay's qt5 and the Linux SDK's Qt pin, with the QMutex lost wake-up fix of #1453 (`1001-natron-qmutex-fix-lost-wakeup-arm64.patch`, the `-p1` version of the patch of [#1453](https://github.com/NatronGitHub/Natron/pull/1453), which is for MacPorts' qt5-qtbase). Qt 5's QMutex never uses futexes on Windows, and on a weakly ordered CPU (ARM64) a thread can sleep forever on an unlocked mutex (#1451). x86-64 is not affected in practice (every CAS is a full barrier there), so UCRT64 keeps MSYS2's (KDE fbed962c31). It replaces MSYS2's package, see "Packages that replace MSYS2's" below; delete it once MSYS2 ships the fix (a KDE `kde/5.15` backport, #1546). MSYS2's qt5-tools (UiTools) is the official 5.15.19 tarball, without KDE's three small patches (not replaced here); the packages ship no Qt SVG and no qtimageformats plug-ins. MSYS2's qt6-base (6.12) uses `WaitOnAddress` and is not affected. |
| `libultrahdr` 1.5.1-1.2 | MSYS2's libultrahdr built without OpenGL ES (`UHDR_ENABLE_GLES=OFF`), as on macOS and Linux, for `natron_openimageio` (Ultra HDR JPEG). MSYS2's imports ANGLE's `libEGL.dll` and `libGLESv2.dll`, which the installers would then bundle in `bin/`; Qt 5, built with `-opengl dynamic`, would use them for an OpenGL ES context on machines without desktop OpenGL 2.0, instead of failing clearly. OIIO never uses libultrahdr's GPU path. It replaces MSYS2's package, see "Packages that replace MSYS2's" below. MSYS2 keeps GLES on, so a newer MSYS2 package is rebased on, never taken (`NATRON_REPO_OVERRIDES_REQUIRED`); if MSYS2 moves to a libultrahdr 2.x that OpenImageIO 3.2.3 can't build with, keep 1.5.1 with `epoch=1`. |
| `x265` 4.4-1.1 | MSYS2's x265 (the multilib build: 8-bit, with the 10- and 12-bit libraries linked in) built with `ENABLE_ALPHA` in all three, as on macOS and Linux, so that `natron_ffmpeg-gpl2`'s libx265 encoder writes HEVC with alpha (`yuva420p`); MSYS2's has no alpha, and FFmpeg then fails with "Loaded libx265 does not support alpha layer encoding". `ENABLE_ALPHA` changes no structure of `x265.h`, so MSYS2's packages built against MSYS2's x265 keep working with it. It replaces MSYS2's package, see "Packages that replace MSYS2's" below; MSYS2 builds it without alpha, so a newer MSYS2 package is rebased on, never taken (`NATRON_REPO_OVERRIDES_REQUIRED`). |
| `natron_boost`, `natron_boost-libs` 1.91.0 | Boost 1.91, the [VFX Reference Platform](https://vfxplatform.com/#reference-platform) CY2027's version, which the macOS (MacPorts' `boost191`) and Linux (`pkg/boost.sh`) SDKs use too: MSYS2's `boost` is newer (1.93). MSYS2's PKGBUILD of 1.91.0 (msys2/MINGW-packages fdf5aa9bf981) with its patches and Boost.Locale's fix for CMake 4.5 (from Boost 1.93), under Natron's names, with the dependencies of MSYS2's current toolchain, and MSYS2's x86-64 baseline instead of x86-64-v2 (Natron.exe loads `boost_serialization` at start, see below). Natron links it (`natron_openimageio` uses no Boost). It replaces MSYS2's `boost` and `boost-libs` (`provides`, `conflicts`), see "Packages that replace MSYS2's" below. Delete it when the VFX Reference Platform year of the branch's next release allows MSYS2's version. |
| `openjpeg2` 2.5.4-2.1 | MSYS2's OpenJPEG with the fix of [uclouvain/openjpeg#1674](https://github.com/uclouvain/openjpeg/pull/1674) for CVE-2026-107080 (out-of-bounds read and write in the encoder), which no OpenJPEG release has yet. OpenImageIO, FFmpeg and poppler link it. It replaces MSYS2's package, see "Packages that replace MSYS2's" below; an MSYS2 openjpeg2 of the same version or newer stops the build (`NATRON_REPO_OVERRIDES_REQUIRED`) until someone checks that it has the fix; then delete this one. |
| `libsndfile` 1.2.2-1.1 | MSYS2's libsndfile with the upstream fixes for CVE-2026-37555, -88372, -88386 and -109828, which no libsndfile release has yet. SoX links it. It replaces MSYS2's package, see "Packages that replace MSYS2's" below; an MSYS2 libsndfile of the same version or newer stops the build (`NATRON_REPO_OVERRIDES_REQUIRED`) until someone checks that it has the fixes; then delete this one. |
| `librsvg` 2.63.5-1.1 | MSYS2's librsvg, built offline with the Rust crates of Natron's vendor archive `librsvg-2.63.5-vendor.tar.xz` (on the SDK source mirror; the same file as the Linux SDK's and the MacPorts overlay's, made by `tools/license/cargo-vendor-archive.sh`), instead of downloading them from crates.io. The crates are compiled into `librsvg-2-2.dll`, which openfx-arena and `natron_ffmpeg-*` link, so they are part of its corresponding source; MSYS2's source package doesn't contain them, and this package's sources (the archive included) are on the mirror. It replaces MSYS2's package, see "Packages that replace MSYS2's" below; an MSYS2 librsvg of the same version or newer stops the build (`NATRON_REPO_OVERRIDES_REQUIRED`): rebase this one on MSYS2's PKGBUILD, with a new vendor archive (`pkg/librsvg.sh` says how). |
| `poppler` 26.12.0-1.1 | MSYS2's poppler without the NSS backend of PDF signatures (`-DENABLE_NSS3=OFF`; MSYS2 builds it without GPGME already), as on macOS and Linux, so that the packages ship neither NSS (`nss3.dll`, `nssutil3.dll`, `smime3.dll`) nor NSPR (`libnspr4.dll`, `libplc4.dll`, `libplds4.dll`): openfx-arena's ReadPDF, which links `libpoppler-glib`, renders pages and never checks a signature. Only the library: no Qt 5 and Qt 6 bindings (`poppler-qt5`, `poppler-qt6`), which Natron doesn't use; `package()` fails if `config.h` enables a signature backend. `keys/pgp` has the release signer's public key. It replaces MSYS2's package, see "Packages that replace MSYS2's" below; MSYS2 builds it with NSS, so a newer MSYS2 package is rebased on, never taken (`NATRON_REPO_OVERRIDES_REQUIRED`). |
| `natron_sox` 14.9.0.1 | [sox_ng](https://codeberg.org/sox_ng/sox_ng), the maintained fork of SoX, for openfx-arena's AudioCurve, instead of MSYS2's `sox` (a 2019 snapshot of the unmaintained SoX 14.4.2, with unpatched CVEs). Built with `--enable-replace`, so that it installs the SoX names (`sox.h`, `sox.pc`, `sox.exe`); the DLL is `libsox_ng-5.dll`. Built without the Opus reader (`--without-opus`): sox_ng's `src/opus.c` is GPL 2.0 only, which the installers, GPL 3.0 as a whole, can't include. It provides and conflicts with MSYS2's `sox`. |
| `natron_ffmpeg-gpl2` 9.1 | FFmpeg for openfx-io, GPL-2.0-or-later (`--enable-gpl` without `--enable-version3`; MSYS2's FFmpeg is GPLv3), with the same version and configure options as Natron's macOS (MacPorts `+gpl2 +natronmini`) and Linux builds, apart from the threads and the hardware codecs (`--disable-autodetect`), in the private prefix `${MINGW_PREFIX}/ffmpeg-gpl2`. Hardware encoders: Media Foundation, and on UCRT64 also NVENC (NVIDIA driver 570 or later), AMF and QSV, as on Linux (MSYS2's `ffnvcodec-headers` and `amf-headers` to build, `libvpl` at run time); `check()` fails if one is missing. It uses MSYS2's `libx264` (ABI 165), so there is only one x264. |
| `natron_ffmpeg-lgpl` 9.1 | FFmpeg for openfx-io in COMMERCIAL builds, LGPL-2.1-or-later (#1302): MSYS2 has no LGPL FFmpeg. The configuration of `natron_ffmpeg-gpl2`, hardware encoders included, without `--enable-gpl`, x264, x265 and Xvid (the same as the macOS subport `ffmpeg-lgpl`), in `${MINGW_PREFIX}/ffmpeg-lgpl`. Its `check()` fails if `ffmpeg -L` or the libraries' licence strings are not LGPL 2.1. |
| `natron_libheif-lgpl` 1.23.7 | MSYS2's libheif links its encoders directly (`ENABLE_PLUGIN_LOADING=OFF`), including the GPL x264 and x265 (#1177). This is the same libheif without them, in `${MINGW_PREFIX}/libheif-lgpl`: HEIC is still decoded (libde265) and encoded (kvazaar), AVIF too; H.264 HEIF is only decoded. COMMERCIAL installers bundle its `libheif.dll` instead of MSYS2's (same name and ABI, so `natron_openimageio` loads it). Keep its version equal to MSYS2's libheif. |
| `natron_libtiff-lgpl` 4.7.2 | MSYS2's libtiff links JBIG-KIT (`libjbig`, GPL-2.0-or-later). This is the same libtiff without JBIG (LERC, libdeflate, lzma, zstd, WebP and JPEG are kept: their licences allow it), in `${MINGW_PREFIX}/libtiff-lgpl`. COMMERCIAL installers bundle its `libtiff-6.dll` instead of MSYS2's, and not `libjbig`; JBIG-compressed TIFF files can't be read there. Keep its version equal to MSYS2's libtiff. |
| `natron_libraw-gpl3`, `natron_libraw-lgpl` 0.22.3 | LibRaw with the GPL2 and GPL3 demosaic packs (GPL builds; it replaces `natron_libraw-gpl2`, which had the GPL2 pack only), and without them (COMMERCIAL builds), both with a patch that takes the three colours at the middle of each 2x2 block of the half-size image (Bayer and X-Trans), as on macOS and Linux, and with the fixes for CVE-2026-135167, -135177, -150694 and -150718 (upstream commits) and CVE-2026-135176 (Natron's fix), which no LibRaw release has yet. |
| `natron_openimageio` 3.2.3.0 | OIIO, the same version as Natron's macOS build, built against `natron_libraw-gpl3` and MSYS2's OpenColorIO, OpenEXR, Imath and libjxl (JPEG XL, #980), without FFmpeg, for openfx-io, with the same Natron patches as on macOS and Linux. It has the same optional formats as the macOS and Linux builds (GIF, WebP, HTJ2K through MSYS2's OpenJPH, Ultra HDR JPEG through Natron's `libultrahdr`) and no TBB. |
| `natron_seexpr-git` 2.11 | SeExpr 2.11 (the SeExpr 1 API), with Natron's build patches, for openfx-io. |
| `natron_imagemagick` 7.1.2-38 | ImageMagick 7, static, Q32 HDRI, no modules, with Magick++ and OpenMP (libgomp on UCRT64, libomp on CLANGARM64), with only the coders and delegates openfx-arena uses, and a patch that hashes a random seed as 64 bits, as on Linux and macOS (an `unsigned long`, 32 bits on Windows, gave the same seed other random numbers there: openfx-arena's Texture and Sketch, #1634; Sketch at negative frames still differs). MSYS2's imagemagick is a shared Q16 build with modules. |
| `osmesa` (Mesa 25.0.7) | Off-screen Mesa (llvmpipe) and GLU, from [osmesa-install](https://github.com/devernay/osmesa-install), in `${MINGW_PREFIX}/osmesa`. MSYS2's Mesa no longer has OSMesa. It is osmesa-install's prebuilt archive (release `osmesa-mesa-25.0.7-llvm-19.1.7-r3` on both environments, with the sha256 of each pinned in the PKGBUILD): static libraries, with its own static LLVM 19.1.7 (libraries, headers and `llvm-config.exe`) in `${MINGW_PREFIX}/llvm`, so it doesn't depend on MSYS2's llvm (#2042, #2141). `tools/jenkins/common.sh` uses that LLVM, and `build-plugins.sh` links Shadertoy with the archive's `link-flags.txt` (`${MINGW_PREFIX}/osmesa/link-flags.txt`). |
| `natron_python3.13` 3.13.18 | Python 3.13, the [VFX Reference Platform](https://vfxplatform.com/#reference-platform) CY2027's version, which the Windows packages embed: MSYS2's Python is newer (3.14 since January 2026), and MSYS2 keeps no 3.13 package. MSYS2's last 3.13 PKGBUILD (msys2/MINGW-packages 70f2ba8aa, 3.13.11) built in MSYS2's secondary-Python mode, so that every file it installs has the version in its name or path (`python3.13.exe`, `libpython3.13.dll`, `lib/python3.13`) and it installs next to MSYS2's Python, which the build tools (Sphinx) keep using. MSYS2's patches are rebased on 3.13.18, with the 3.14 backport of OpenSSL 4 support (MSYS2's OpenSSL is 4.x), and it keeps MSYS2's x86-64 baseline (Natron.exe loads it at start, see below). It doesn't use libb2 (patch 0104, as MacPorts' `python313` does): `hashlib`'s BLAKE2 is Python's own code, because MSYS2's x86-64 `libb2-1.dll` is built with `-march=native` and needs AVX2. `tools/jenkins/common.sh` builds Natron with, and bundles, the Python that PySide2 is installed for (`lib/python3.X/site-packages/PySide2`), not the `python3` on `PATH`. |
| `natron_shiboken2`, `natron_pyside2` 5.15.19 | MSYS2's PySide2 and Shiboken2, built against `natron_python3.13` instead of MSYS2's Python, with only the Qt modules that Natron ships (`tools/jenkins/qt-modules.sh`) and those that they need (Qt XML Patterns, Qt Tools for QtUiTools, and Qt ActiveQt, a static library, for QtAxContainer), and MSYS2's x86-64 baseline. They have their own names, and provide and conflict with MSYS2's `shiboken2` and `pyside2`: MSYS2 builds those for its own Python, so they must never replace Natron's. `natron-build-deps-qt5` depends on them; an MSYS2 install that has MSYS2's `pyside2` and `shiboken2` must remove them first (`pacman -R ${MINGW_PACKAGE_PREFIX}-pyside2 ${MINGW_PACKAGE_PREFIX}-shiboken2`). `tools/check_overlays.py` reports MSYS2's version of `pyside2`, so that its fixes can be carried over. Delete them, with `natron_python3.13`, once the VFX Reference Platform year of the branch's next release allows MSYS2's Python. |
| `natron-build-deps-common`, `-qt5`, `-qt6` | Meta-packages that install everything needed to build Natron, the plug-ins and the installer: `-qt5` with Qt 5 and PySide2 (RB-2.6), `-qt6` with Qt 6 and PySide6 (RB-2.7; Qt Core5Compat, which Natron doesn't use, is not installed). |

On x86-64 (UCRT64), the packages (except `osmesa`, osmesa-install's prebuilt archive, and `natron_boost`, `natron_python3.13`, `natron_shiboken2` and `natron_pyside2`, which Natron.exe loads at start, see below) are built for Natron 2.6's minimum processor, x86-64-v2 (SSE4.2, POPCNT), as on Linux, where the Rocky Linux 9 compilers default to it (#2949). `makepkg.sh` and `build_natron_package_repo.sh` give `makepkg-mingw` Natron's configuration, `makepkg_natron.conf`: MSYS2's, with `-march=x86-64-v2 -mtune=generic` instead of `-march=nocona -msahf -mtune=generic` in `CFLAGS` and `CXXFLAGS` (a plain `makepkg-mingw` builds for MSYS2's baseline instead). CLANGARM64 keeps MSYS2's flags. Natron itself (`CMakeLists.txt`) and the plug-ins of the Windows installer and portable zip (`tools/jenkins/build-plugins.sh`) are built with the same flags on Windows x86-64; the packages that come from MSYS2 keep MSYS2's baseline, which every x86-64-v2 processor runs, except `libb2`, which MSYS2 builds with `-march=native` (AVX2) and which no bundled package may depend on. Natron's start-up processor check (`Global/CpuCheck.c`) runs after the DLLs are initialized: a package that Natron.exe loads at start (Qt, Boost.Serialization, Python, PySide2, cairo and its dependencies) must keep MSYS2's baseline, or have no initialization code (FreeType, a C library), otherwise a C++ static initializer built for x86-64-v2 would run before the check.

OpenColorIO, OpenEXR and Imath now come from MSYS2, and poppler (with the private headers that ReadPDF uses) from MSYS2's PKGBUILD (see `poppler` above). The Breakpad tools (`dump_syms`, `breakdown`) are gone: releases ship no crash reporter until #1183.

### Packages that replace MSYS2's

Natron's packages normally have their own names (`natron_*`, `osmesa`, `natron-*`), so that they can't clash with MSYS2's. A package that must replace an MSYS2 package for everything that links it (e.g. `freetype`, which harfbuzz, fontconfig, cairo, poppler and Qt depend on) keeps MSYS2's name instead, with MSYS2's PKGBUILD (`PKGBUILD.orig`), Natron's change (`PKGBUILD.patch`, regenerated with `diff -u PKGBUILD.orig PKGBUILD > PKGBUILD.patch`), and a `pkgrel` with a decimal part, such as `1.1` for MSYS2's `1`. It then installs over MSYS2's package with no file conflicts and no `provides`/`conflicts`. `tools/check_overlays.py` reports when MSYS2's PKGBUILD changes, without an MSYS2 checkout (it clones only the directories it needs), and when MSYS2's version is no longer older than ours or than the published one, so that ours is no longer installed; the weekly *Overlay check* workflow keeps its list in the *Overlay upgrades* issue.

Such a package keeps MSYS2's git sources too, so `build_natron_package_repo.sh` can take one that makepkg can't clone from MSYS2's source package of the same version (`<pkgbase>-<pkgver>-<MSYS2's pkgrel>.src.tar.zst` in `mingw/sources` on repo.msys2.org or mirror.msys2.org, which holds makepkg's own clone): invent.kde.org refuses GitHub's runners (HTTP 403), and `qt5-base` clones from it. The source package must carry a good MSYS2 signature (`.sig`), checked by `pacman-key --verify`'s rule (gpg on a copy of pacman's keyring; `pacman-key` refuses `--verify` on GitHub's runners, whose keyring has no `lock-never`), the clone gets a new config with only its origin and loses its hooks, and the job prints a warning. makepkg then checks out the commit that the PKGBUILD pins and checks its `sha256sums` entry as for its own clone, and the PKGBUILD's URL stays the source of record (`SOURCES.txt`, the source mirror).

A PKGBUILD whose sources are signed (`validpgpkeys`, such as `libsndfile`'s `.asc`) keeps its signers' public keys in `keys/pgp/<fingerprint>.asc` next to it, one file per `validpgpkeys` entry, as Arch Linux's packages do: makepkg only checks signatures with keys that are already in the builder's GnuPG keyring, which a CI runner doesn't have, and fetches none. `build_natron_package_repo.sh` and `makepkg.sh` import them first (`import_pgp_keys.sh`, which fails if a file doesn't hold exactly the key of its name), and `tools/check_recipe_files.py` fails when one is missing from git. makepkg still accepts a signature only from a `validpgpkeys` key. Take a key from the signer's own publication or from keys.openpgp.org, check that it verifies the signature of the release (`gpg --verify`), and commit its minimal export (`gpg --armor --export-options export-minimal --export <fingerprint>`); when the key expires, makepkg only warns, and a refreshed copy replaces the file.

### A git source on the SDK source mirror

A package that doesn't replace MSYS2's at MSYS2's version has no MSYS2 source package to take its clone from: `qt5-base` 5.15.19+kde+r97 (CLANGARM64) clones KDE's kde/5.15 at a newer commit than MSYS2's. For such a git source, `build_natron_package_repo.sh` takes a copy of makepkg's clone from the SDK source mirror instead (`git_sources.sh`, `seed_git_sources_from_mirror`), if `git_sources_mirror.txt` lists it: the line `<pkgbase> <name> <commit> <sha256>` names the file `MSYS2-natron/<pkgbase>/<name>-<commit>.git.tar.xz` on the mirror (`https://downloads.sourceforge.net/project/natron/Third_Party/Sources/`), whose sha256 is checked before it is unpacked. The clone then gets the same checks, config and warning as one from MSYS2, and makepkg checks out the pinned commit and checks the PKGBUILD's `sha256sums` entry. `.github/workflows/git_sources_test.sh` tests both fallbacks. To make the file of a new commit, from a machine that invent.kde.org (or the PKGBUILD's host) serves, then upload it to the mirror under that name (`sdk-source-mirror.rst`) and add its line:

```sh
git init -q --bare qtbase && cd qtbase
# the history since the release tag, and the tag: the PKGBUILD's pkgver() counts those commits
git fetch --no-tags --shallow-exclude=refs/tags/v5.15.19-lts-lgpl https://invent.kde.org/qt/qt/qtbase.git <commit>
git fetch --no-tags --depth 1 https://invent.kde.org/qt/qt/qtbase.git refs/tags/v5.15.19-lts-lgpl:refs/tags/v5.15.19-lts-lgpl
git rev-list --count v5.15.19-lts-lgpl..<commit>          # the r<N> of the PKGBUILD's pkgver (97)
git update-ref refs/heads/kde/5.15 <commit> && git symbolic-ref HEAD refs/heads/kde/5.15
git repack -a -d -q && rm -f objects/pack/multi-pack-index
printf '[core]\n\trepositoryformatversion = 0\n\tbare = true\n' > config   # no local settings
rm -rf hooks info description FETCH_HEAD && cd ..
git -C qtbase archive --format tar <commit> | sha256sum   # the PKGBUILD's sha256sums entry
# owned by root:root, not by your account (GNU tar: --owner=0 --group=0 --numeric-owner)
tar --format ustar --uid 0 --gid 0 --uname root --gname root -cf - qtbase | xz -6 > qtbase-<commit>.git.tar.xz
sha256sum qtbase-<commit>.git.tar.xz                       # the line of git_sources_mirror.txt
```

The job that publishes the Windows packages needs another file of the same commit on the mirror, `git/<name>-<commit>.tar.xz` (the source of the package that it publishes): `source-archive.sh stage` makes it, in step 4 of "Rebuilding and publishing it" below.

pacman takes a package from the *first* repository in `pacman.conf` that has it, without comparing versions, and `[natron]` comes after MSYS2's repositories. So neither `pacman -S` (or a dependency of `natron-build-deps-*`) nor `pacman -Syu` installs these packages from `[natron]`. They are listed in `NATRON_REPO_OVERRIDES` (`natron_repo_common.sh`), and `natron_repo_install_overrides` installs each of them explicitly, as `natron/<package>`, if and only if its version is newer than MSYS2's (`vercmp`). `build_natron_package_repo.sh` builds them first and installs them (without `--overwrite`, so that a file conflict fails the build), and `install_natron_pacman_repo.sh` installs them for the installer builds. Once installed, a later `pacman -Syu` keeps them ("local is newer than ucrt64") until MSYS2 has a higher version.

Because `1.1` sorts below `2`, an MSYS2 rebuild with the fix (`2.15.0-2`) or a new release (`2.15.1`) wins automatically: `natron_repo_install_overrides` then keeps MSYS2's package and emits a `::warning::` annotation, and `pacman -Syu` replaces Natron's. A package whose fix must not be lost (`NATRON_REPO_OVERRIDES_REQUIRED`: `qt5-base`, whose fix prevents the #1451 hang, `libultrahdr`, which MSYS2 builds with OpenGL ES, `x265`, which MSYS2 builds without alpha, `openjpeg2` and `libsndfile`, whose CVE fixes no release has yet, `librsvg`, whose Rust crates MSYS2's source package lacks, and `poppler`, which MSYS2 builds with NSS) makes `natron_repo_install_overrides` fail with an `::error::` instead, until MSYS2's package has been checked: delete Natron's, or rebase it on MSYS2's new PKGBUILD. When that happens, check that MSYS2's package has the fix, then delete the package: remove its directory, its entries in `build.sh`, `build_natron_package_repo.sh` and `NATRON_REPO_OVERRIDES`, and its row in the table above, and bump `windows_pacman_repo_version.txt`. Don't keep it around deprecated.

`natron_boost` and `natron_boost-libs` are the other kind: a pinned *older* version of MSYS2's `boost` and `boost-libs` (the VFX Reference Platform's), which no version order would ever make pacman pick. They have their own names, with `provides` and `conflicts` on MSYS2's, and are in `NATRON_REPO_OVERRIDES` too: `natron_repo_install_overrides` first uninstalls the installed MSYS2 packages that they conflict with (`pacman -Rdd`: their `provides` satisfy the packages that depend on them, and `pacman -S --noconfirm` would refuse the conflict), then installs them, before `natron-build-deps-common` (which depends on `natron_boost`) is installed. It checks every override before it removes anything, and refuses, with an error that names them and removing nothing, when a package other than the ones it replaces (MSYS2's `boost` for `boost-libs`) requires `boost` or `boost-libs`: such a program, built against MSYS2's newer Boost, would load the older DLLs under the same names; uninstall it, or use a separate MSYS2 installation. If `pacman -S` fails after the removal (a download error), run the script again: nothing is left to remove, and it installs Natron's. The CI jobs that don't use the repository (`ci.yml`, `windows_arm64.yml`, `render_soak.yml`) keep MSYS2's Boost.

To install such a package by hand from a local build of the repository: `pacman -S natron/${MINGW_PACKAGE_PREFIX}-freetype`, or `pacman -U ${MINGW_PACKAGE_PREFIX}-freetype-*-any.pkg.tar.*` in its directory.

### When to rebuild the package repository

Rebuild it after changing anything under `tools/MINGW-packages`, and also when MSYS2 itself moves under the packages, even if no PKGBUILD changed. The packages in a zip are built against the MSYS2 of the day they were built, and break when MSYS2 changes ABI. For example, the `20250524-1` packages stopped loading in 2026:

- `natron_poppler` and `natron_openimageio` import `__emutls_v.*` symbols from libstdc++. They went away when MSYS2 moved GCC to native TLS, so `Arena.ofx` can't load.
- `natron_ffmpeg-gpl2` imports `libx265-215.dll` and `libbluray-2.dll`, which MSYS2 replaced with newer sonames (`libx265-217.dll`, `libbluray-3.dll`), so `IO.ofx` can't load.

Every package must then be rebuilt against the current toolchain (a full rebuild, not only the packages whose PKGBUILD changed). The symptom is an OFX plug-in that fails to load with "The specified module could not be found", e.g. in the "Verify plugin loading" step of the installer workflow. To see what a DLL imports, run `objdump -p some.dll | grep 'DLL Name'` in the MSYS2 shell.

### Rebuilding and publishing it

For CLANGARM64, run the workflow with `msystem` set to `CLANGARM64` (or `both`): it runs on GitHub's `windows-11-arm` runner, and its artifact and zip are `natron_package_repo-clangarm64-<version>` (`install_natron_pacman_repo.sh` looks for `natron_package_repo-<msystem>-<version>.zip` in environments other than UCRT64). `build_installer.yml` has the same `msystem` input.

1. On a branch, bump `windows_pacman_repo_version.txt` to a new version, e.g. today's date: `20261116-1` (increment the last number for a second build on the same day). Bump the `pkgrel` of any PKGBUILD whose output changes.
2. Run the "Build pacman repo" workflow on that branch (Actions → Build pacman repo → Run workflow; it also runs on `v*` tags). It runs `build_natron_package_repo.sh` on a clean runner and uploads the repository as the artifact `natron_package_repo-<version>`, named after the version read from `windows_pacman_repo_version.txt`. Check that the run passes: the job continues after a package failure so that its cache is saved, then fails in its last step.
3. Download the artifact. GitHub serves it as `natron_package_repo-<version>.zip`, with the repository files (`*.pkg.tar.*` and the repository database) at the top level, which is the layout that `install_natron_pacman_repo.sh` expects, and the `SOURCES.txt` that says where its source is. Download the artifact `natron_package_repo-<version>-sources` too, and unzip it: it has `natron_package_repo-<version>.SOURCES.txt`, the same directions, and `natron_package_repo-<version>.sources.tar.xz`, the manifest of every source of the zip (`tools/license/source-archive.sh collect -S`).
4. Upload the zip to the `windows-mingw-package-repo` release (maintainers only), with its `.sha256` and the two files of its sources, which `prune` keeps and deletes with it (the zip's licences need the directions next to it), then stage its sources on SourceForge (see "The corresponding source of the packages" in `Documentation/source/maintainers/sdk-source-mirror.rst`). Uploading the two files later, to a zip already published, moves its date (the newest upload date of its assets), and the retention rule then counts it as a new zip. Then apply the retention rule of the SDK releases (#2156; "The SDK releases" in `Documentation/source/maintainers/github-builds.rst`): the zips older than 30 days are deleted, except the two newest of each environment and the ones given with `-k` (the versions that RB-2.6 and RB-2.7 pin). `prune -n` only prints what it would delete.

   First, tag the Natron commit that its `SOURCES.txt` names (`sdk/natron_package_repo-<version>`, and `sdk/natron_package_repo-clangarm64-<version>` for CLANGARM64), so that it stays reachable once the branch that built it is rebased or deleted ("The SDK releases" in `Documentation/source/maintainers/github-builds.rst`): `keep` fails if the tag is at another commit, and if it can't be made it prints the `git` commands that make it. The tag is never deleted, not even when `prune` deletes the zip.

   ```sh
   for n in natron_package_repo-<version> natron_package_repo-clangarm64-<version>; do   # (the ones you upload)
       .github/workflows/sdk_release.sh -R NatronGitHub/Natron keep "$n" "$(sed -n -E '1s/.*, commit ([0-9a-f]{40}):$/\1/p' "$n.SOURCES.txt")"
   done
   .github/workflows/sdk_release.sh -R NatronGitHub/Natron upload windows-mingw-package-repo natron_package_repo-<version>.zip \
       natron_package_repo-<version>.SOURCES.txt natron_package_repo-<version>.sources.tar.xz
   .github/workflows/sdk_release.sh -R NatronGitHub/Natron prune -u '[0-9]+-[0-9]+' \
       -k natron_package_repo-<pinned version> -k natron_package_repo-clangarm64-<pinned version> \
       windows-mingw-package-repo natron_package_repo- natron_package_repo-clangarm64-
   ```

   A run of the workflow on RB-2.6 applies the same rule (its `prune` job). A zip without its `.sha256` counts as an incomplete upload: it is never one of the two newest, and it is deleted after 30 days unless `-k` keeps it. **Once, before the first prune**, upload the `.sha256` of the zips published before #2156 (by hand: they had none):

   ```sh
   d=$(mktemp -d) && cd "$d"
   gh release download windows-mingw-package-repo -R NatronGitHub/Natron -p 'natron_package_repo-*.zip'
   for z in natron_package_repo-*.zip; do sha256sum "$z" > "$z.sha256"; done
   gh release upload windows-mingw-package-repo -R NatronGitHub/Natron natron_package_repo-*.zip.sha256
   ```

   A fork can upload the zip to a release with the same tag on the fork. A branch or tag that pins a version older than 30 days, and not among the two newest, loses its zip: it then needs a rebuilt one (RB-2.5's `20240516-1` was already missing on 2026-11-30).
5. Run "Build Installer" on the branch and check that it finds the zip and that the plug-ins load. Then merge the branch.

Until the new zip is published, every installer run on that branch fails, unless it is given the artifact of step 2 (kept 14 days) with `pacman_repo_run_id`. Publish the zip before merging: the weekly run (below) can't take an artifact.

### The weekly installer build

`build_installer.yml` also runs every Sunday at 06:17 UTC (`schedule:`; GitHub runs it on the default branch, RB-2.6), in UCRT64 and CLANGARM64 (x86_64 and ARM64 packages), GPL only, like the tag runs. It is never skipped, even if the branch didn't change, because `setup-msys2` updates MSYS2 (`update: true`) on every run: the weekly run is what finds an MSYS2 change that breaks the installer (e.g. a soname bump under the pinned packages, see "When to rebuild the package repository") before a release does.

It uses the published zips of the pinned version (`natron_package_repo-<version>.zip` and `natron_package_repo-clangarm64-<version>.zip`), like the tag runs, and fails with an error naming the zip if it isn't on the `windows-mingw-package-repo` release. It doesn't build the package repository itself: that would add 1 to 3 hours of Windows runner time to the installer's (up to 5 hours), every week, and would test packages that are not the ones a release ships. Publishing the zip (step 4 above) fixes such a failure. The installer (`<name>-Setup.exe`), the portable zip (its files at its root, no Setup.exe in it), the test results, the unit-test failures and the comparison with the previous installer are workflow artifacts, kept 14 days; on pre-release tags, the installer, the portable zip and the test results are also attached to the GitHub pre-release. A manual run cancels the previous manual run of the same branch, but never a weekly or tag run.

Nothing builds the package repository itself on a schedule (`build_pacman_repo.yml` runs by hand and for `v*` tags), so a PKGBUILD that breaks against a newer MSYS2 is only seen at its next rebuild.

The software OpenGL renderer of the packages, on both environments (`bin/mesa`, the installer's "OpenGL Software Renderer" component, #2847), is not an MSYS2 package: it is osmesa-install's Mesa WGL build (`opengl32.dll` and `libgallium_wgl.dll`, LLVM linked statically, only Windows system DLLs needed), which `build-Windows-installer.sh` downloads by its pinned URL and sha256.

## Windows on ARM64 (CLANGARM64)

Native ARM64 Natron (#1494) uses MSYS2's CLANGARM64 environment: clang, libc++, libunwind and LLVM's libomp (`llvm-openmp`), never gcc or MSVC. MSYS2 has no gcc, `gcc-libs` or `libgomp` there, so the PKGBUILDs depend on the virtual packages `cc`, `cc-libs` and `omp` (`omp` is provided by `libgomp` on UCRT64 and by `llvm-openmp` on CLANGARM64). Every MSYS2 package that Natron, its package repository and the plug-ins (openfx-misc, openfx-io, openfx-arena, openfx-gmic) use on UCRT64 exists in CLANGARM64, with the same versions (checked against the repository databases on 2026-11-20, see #1494). Only OSMesa is not an MSYS2 package on either environment (Natron's `osmesa`).

What is built differently there:
- `qt5-base`: Natron's, with the QMutex fix (see the table above).
- `natron_libtiff-lgpl`: `prepare()` runs `autoreconf -fiv` with clang, as MSYS2's libtiff does (libtool's clang support).
- `build-Windows-installer.sh`: Setup.exe is compiled with `/DNatronArch=arm64`.

Not verified on ARM64 hardware yet (#1494): OSMesa (llvmpipe) for Shadertoy, and the OpenMP link of the static ImageMagick in openfx-arena.

## Toolchain drift

MSYS2 is a rolling distribution, so the Windows build breaks from time to time with no change in Natron. These are the changes that broke it in 2026 (#1083), and how the build scripts deal with them. Check them first when the Windows build breaks again.

- **`qmake` was renamed `qmake-qt5`.** MSYS2 made Qt6 the default Qt and renamed Qt5's `qmake.exe` to `qmake-qt5.exe` (msys2/MINGW-packages 389f888c), and installs Qt 5 and Qt 6 side by side. `tools/jenkins/common.sh` doesn't use qmake: it finds the Qt prefix through Qt's CMake files (`lib/cmake/Qt${QT_VERSION_MAJOR}/Qt${QT_VERSION_MAJOR}Config.cmake`), and sets and exports `QTDIR`. Natron itself is built with CMake only, and `launchBuildMain.sh` reads the Qt version from `Qt${QT_VERSION_MAJOR}ConfigVersion.cmake` early, prints e.g. `QTDIR=/ucrt64 has Qt 5.15.19`, and stops with an error if Qt ${QT_VERSION_MAJOR} isn't there (only a warning for plug-in CI builds, which don't need Qt). A wrong `QTDIR` would otherwise only show up much later, in the CMake configure step.
- **Two x264 ABIs** (until FFmpeg 9 replaced FFmpeg 4.4 and `natron_x264` was removed). MSYS2 renamed `x264-git` to `libx264`, which ships `libx264-165.dll` and is needed by MSYS2's `libheif`, while `natron_ffmpeg-gpl2` links `libx264-164.dll` from `natron_x264`. Both DLLs are needed, and both are bundled in GPL builds (`genDllVersions.sh` bundles them only when `NATRON_LICENSE=GPL`; COMMERCIAL builds bundle `natron_libheif-lgpl`, which doesn't link x264, see #1177): `genDllVersions.sh` uses `catAllDlls libx264-`, which emits every match, instead of `catDll`, which fails when more than one DLL matches. To avoid file conflicts with `libx264` (`x264.h`, `libx264.dll.a`, `x264.pc`), `natron_x264` installs into the private prefix `${MINGW_PREFIX}/natron_x264` and only puts `libx264-164.dll` in `${MINGW_PREFIX}/bin`. `natron_ffmpeg-gpl2` finds it through `PKG_CONFIG_PATH`. Note that `build_installer.yml` installs `natron-build-deps-qt5` with `pacman --overwrite "*"`, which hides this kind of conflict: only the "Build pacman repo" workflow, which installs packages without `--overwrite`, shows it. Since #1133 step 5, `genDllVersions.sh` takes the DLL names from the import tables (ntldd), so it needs no such special cases any more.
- **PySide major version.** `catDll libpyside` also matched `libpyside6` and `libpyside6qml` once Qt6 was installed next to Qt5 (`natron-build-deps-qt6`). PySide2 goes with Qt5 and PySide6 with Qt6, so the PySide major isn't `QT_VERSION_MAJOR`: `genDllVersions.sh` maps it explicitly (Qt5 → `libpyside2`/`libshiboken2`, Qt6 → `libpyside6`/`libshiboken6`), and matches `libpyside6.` and `libshiboken6.` (the main DLL names continue with a dot and the Python extension suffix) so that `libpyside6qml` isn't picked up. Since #1133 step 5, `genDllVersions.sh` takes the DLL names from the import tables (ntldd), so it needs no such special cases any more.
- **The bundled Python standard library.** `tools/jenkins/zip-python-mingw.sh` copies the packages listed in `PYDIRS`, plus the top-level `*.py` modules. Python 3.13 removed `lib2to3` (deprecated since 3.11) and `msilib` (one of the "dead batteries" of PEP 594): entries of `PYDIRS` that don't exist are now skipped, so names kept for older Pythons are harmless. Modules that become packages fall out of the `*.py` glob and silently disappear from the zip unless they are added to `PYDIRS`: `pathlib` and `sysconfig` (3.13), `string` (3.14), as well as the new `compression` package (3.14). The build doesn't fail, but the bundled interpreter can't `import string`. Check for this after every upgrade of the bundled Python (`natron_python3.13`).
- **dump_syms with GCC 16** (the package was later removed, with Breakpad). The `mingw-w64-dump_syms` PKGBUILD built only the target that it packages (`make src/tools/windows/dump_syms_dwarf/dump_syms.exe`). `microdump_stackwalk`, which a bare `make` also builds, doesn't link with GCC 16 (undefined vtable for `google_breakpad::FastSourceLineResolver::Module`), because its target in breakpad's `Makefile.am` doesn't list `fast_source_line_resolver.o`.
- **PySide2 is gone from MINGW64.** On 2026-10-13 MSYS2 dropped `pyside2`, `shiboken2` and `pyside6` from the MINGW64 environment (msys2/MINGW-packages#32417). `natron-build-deps-qt5` depends on them, so it can no longer be installed on MINGW64, and the Windows installer and package-repository workflows (`build_installer.yml`, `build_pacman_repo.yml`) must move to UCRT64 (#1133).
- **Checking out a commit.** `tools/jenkins/checkout-repository.sh` can now check out a full 40-character commit sha (e.g. `NATRON_GIT_COMMIT`, `OPENFX_*_GIT_COMMIT`): it clones the branch (or the default branch) and fetches the commit. Before this, the sha was passed to `git clone -b`, which only accepts a branch or a tag.
