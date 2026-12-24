Instructions for installing Natron from sources on Microsoft Windows
====================================================================

# Installing with MSYS2

[MSYS2](https://sourceforge.net/projects/msys2/) is a unix-like toolchain that can be used to build Windows applications on Windows 8.1/10/11. It provides everything required by Natron and the OFX plug-ins.

Natron is built with **CMake** in an MSYS2 **UCRT64** shell, with MSYS2's own packages: see [Build](#build).

The [SDK instructions](tools/MINGW-packages/README.md) set up the environment for the OFX plug-ins and the release packages (the Windows installer and portable zip), which need Natron's own MSYS2 packages (`tools/MINGW-packages`). The SDK is two downloads, as on macOS and Linux (see "The SDK releases" in `Documentation/source/maintainers/github-builds.rst`): the OSMesa/LLVM archive of the [osmesa-install releases](https://github.com/devernay/osmesa-install/releases) (`-windows-ucrt64-x86_64.tar.xz`, with `SHA256SUMS`, which Natron's `osmesa` package repackages), and the package repository, `natron_package_repo-[<msystem>-]<version>.zip` of the [windows-mingw-package-repo release](https://github.com/NatronGitHub/Natron/releases/tag/windows-mingw-package-repo), `<version>` being the one of `tools/MINGW-packages/windows_pacman_repo_version.txt`. The release keeps the zips of the last 30 days, always the two newest of each environment, and the versions that RB-2.6 and RB-2.7 pin; a version that only an older branch or tag pins may be gone, and must then be rebuilt. Downloading with `gh` needs a token (`gh auth login`); a plain download of `https://github.com/NatronGitHub/Natron/releases/download/windows-mingw-package-repo/<zip>` doesn't. The UCRT64 package repository is built in UCRT64, like Natron, and the CLANGARM64 one in CLANGARM64. The packaging scripts (`tools/jenkins`, `build_installer.yml`) build Natron with CMake in UCRT64 too. You don't need any of this to build Natron itself.

## Maintaining the Windows build

MSYS2 is a rolling distribution, so the Windows build sometimes breaks with no change in Natron. [tools/MINGW-packages/README.md](tools/MINGW-packages/README.md) describes the known cases ("Toolchain drift") and how to rebuild and publish the Natron package repository ("The package repository"). In short:

- Qt 5 and Qt 6 are installed side by side (Qt5's qmake is now `qmake-qt5`). `tools/jenkins/common.sh` finds the Qt prefix through Qt's CMake files (`lib/cmake/Qt5/Qt5Config.cmake`), and `launchBuildMain.sh` stops early if Qt 5's CMake files (`lib/cmake/Qt5/Qt5ConfigVersion.cmake`) aren't there.
- Natron's `natron_ffmpeg-gpl2` (FFmpeg 9.1, GPL 2.0 or later) uses MSYS2's `libx264` (`libx264-165.dll`), the same one MSYS2's `libheif` uses: there is only one x264. It is bundled in GPL builds only. Both FFmpeg packages have the hardware video encoders: Media Foundation (`h264_mf`, `hevc_mf`, `av1_mf`), and on x86-64 also NVIDIA NVENC (NVIDIA driver 570 or later), AMD AMF and Intel QSV, built with MSYS2's `ffnvcodec-headers`, `amf-headers` and `libvpl`. NVENC and AMF load the GPU driver's DLL when they are used, and `libvpl-2.dll`, which is bundled, loads Intel's runtime: an encoder whose driver is missing fails when the render opens it. COMMERCIAL builds use `natron_ffmpeg-lgpl` (the same FFmpeg without the GPL libraries) and bundle `natron_libheif-lgpl`'s `libheif.dll` (MSYS2's libheif without x264 and x265) instead of MSYS2's, as well as `natron_libtiff-lgpl`'s `libtiff-6.dll` (MSYS2's libtiff without JBIG-KIT, which is GPL) and no `libjbig`, and `build-Windows-installer.sh` fails if `tools/jenkins/check-commercial-bundle.sh` finds a GPL component in them.
- The packages bundle `libpyside2`/`libshiboken2` for Qt5 and `libpyside6`/`libshiboken6` for Qt6. The Qt5 packages embed Python 3.13, the VFX Reference Platform's, with the PySide2 and Shiboken2 built for it, all three from Natron's package repository (`natron_python3.13`, `natron_pyside2`, `natron_shiboken2`): MSYS2 only has a newer Python, which stays installed next to it for the build tools. `tools/jenkins/common.sh` builds Natron with the Python that PySide is installed for, not the `python3` on `PATH`. The build described below, like the Windows CI, uses MSYS2's own Python, PySide2 and qtpy instead. Natron's PySide2 and Shiboken2 conflict with MSYS2's `pyside2` and `shiboken2`, so an MSYS2 install has one or the other: build the packages in a separate MSYS2 install, or remove Natron's (`pacman -R ${MINGW_PACKAGE_PREFIX}-natron-build-deps-qt5 ${MINGW_PACKAGE_PREFIX}-natron_pyside2 ${MINGW_PACKAGE_PREFIX}-natron_shiboken2`) before installing the packages below.
- The bundled Python standard library is listed in `tools/jenkins/zip-python-mingw.sh`. Modules removed from the stdlib (e.g. `lib2to3` and `msilib` in Python 3.13) are skipped, and modules that became packages (`pathlib` and `sysconfig` in 3.13, `string` in 3.14) must be listed there.
- Natron's package repository is built in MSYS2 UCRT64 and contains only what MSYS2 doesn't provide in the form Natron needs (see "Which packages Natron builds" in [tools/MINGW-packages/README.md](tools/MINGW-packages/README.md)). The Breakpad tools are no longer built: releases ship no crash reporter.
- The packages (`tools/jenkins/build-Windows-installer.sh`) also need MSYS2's `mesa` (`pacman -S ${MINGW_PACKAGE_PREFIX}-mesa`, a dependency of `natron-build-deps-common`), on UCRT64 and on CLANGARM64: its `opengl32.dll` and the DLLs it needs are the software OpenGL renderer of `bin/mesa` (the installer's "OpenGL Software Renderer" component). You don't need it to build Natron.
- Natron's `osmesa` package (OSMesa for openfx-misc's Shadertoy) is osmesa-install's prebuilt archive (Mesa 25.0.7 with its own static LLVM 19.1.7 in `${MINGW_PREFIX}/llvm`), on UCRT64 and on CLANGARM64, so MSYS2's llvm updates no longer break the package repository.
- Natron's package repository also has a `freetype` (2.15.0-1.2, MSYS2's 2.15.0-1 with the upstream fix 05f343a for rotated mirrored text), and on CLANGARM64 a `qt5-base` (5.15.19+kde+r97-1, MSYS2's moved to a newer commit of KDE's [Qt5 Patch Collection](https://community.kde.org/Qt5PatchCollection), the one that the macOS and Linux builds use, with a QMutex fix for ARM64), a `libultrahdr` (1.5.1-1.2, MSYS2's built without OpenGL ES) and an `x265` (4.4-1.1, MSYS2's built with `ENABLE_ALPHA`, so that FFmpeg writes HEVC with alpha), that replace MSYS2's. pacman never takes them from `[natron]` by itself: `natron_repo_install_overrides` (`tools/MINGW-packages/natron_repo_common.sh`) installs them as long as they are newer than MSYS2's. Delete each once MSYS2 ships its fixes (see "Packages that replace MSYS2's" in [tools/MINGW-packages/README.md](tools/MINGW-packages/README.md)). It also has `natron_boost` and `natron_boost-libs` (Boost 1.91.0, the VFX Reference Platform's), which `natron_repo_install_overrides` installs in place of MSYS2's newer `boost` and `boost-libs`.
- The Windows package workflow (`build_installer.yml`, which makes the installer, `<name>-Setup.exe`, and the portable zip, two separate downloads) runs every Sunday on RB-2.6, on demand and for `v*` tags; the weekly and tag runs build both the x86_64 (UCRT64) and the ARM64 (CLANGARM64) packages. It downloads `natron_package_repo-<version>.zip` (`<version>` from `tools/MINGW-packages/windows_pacman_repo_version.txt`; `natron_package_repo-clangarm64-<version>.zip` for ARM64) from the `windows-mingw-package-repo` release of the repository it runs from, then from NatronGitHub/Natron, and fails if neither has it (a manual run can use a "Build pacman repo" artifact instead, see [tools/MINGW-packages/README.md](tools/MINGW-packages/README.md)). The installer and the portable zip are workflow artifacts, kept 14 days; on pre-release tags (`v*-alpha*`, `-beta*`, `-rc*`, `-RC*`), they and the test results are also attached to the GitHub pre-release, as the Linux and macOS packages are. After an MSYS2 toolchain change (e.g. the `__emutls_v.*` symbols removed when GCC moved to native TLS, or new sonames of libx265 or libbluray), every package must be rebuilt, the zip published, and `windows_pacman_repo_version.txt` bumped.

### OpenFX

Natron uses the OpenFX API, before building you should make sure it is up to date.

For that, go under Natron and type

```
git submodule update -i --recursive
```

### Download OpenColorIO-Configs

The OCIO configs are not in the Natron repository: they are the archive of a `Natron-v<version>` tag of [NatronGitHub/OpenColorIO-Configs](https://github.com/NatronGitHub/OpenColorIO-Configs/tags), the version that this source tree uses. In a git clone of Natron, from its root, this command, in the MSYS2 shell, downloads that archive and unpacks it into `OpenColorIO-Configs`, with wget or curl:

```
.github/workflows/download_test_data.sh ocio OpenColorIO-Configs
```

The script is only in a git clone (source archives leave out `.github`). From a source archive, download instead the `.tar.gz` archive of the latest `Natron-v<X.Y>` or `Natron-v<X.Y>_r<N>` tag of the [tags page](https://github.com/NatronGitHub/OpenColorIO-Configs/tags) for your Natron version X.Y, unpack it at the root of the source tree, and rename its folder `OpenColorIO-Configs`.

### Nodes

Natron's nodes are contained in separate repositories. To use the default nodes, you must also build the following repositories:

    https://github.com/NatronGitHub/openfx-misc
    https://github.com/NatronGitHub/openfx-io


You'll find installation instructions in the README of both these repositories. Both openfx-misc and openfx-io have submodules as well. Natron builds the plug-ins with CMake only (`tools/jenkins/build-plugins.sh`).

Plugins must be installed in /usr/OFX/Plugins on Linux
Or in a directory named "Plugins" located in the parent directory where the binary lies, e.g.:


    bin/
        Natron
    Plugins/
        IO.ofx.bundle


## Build

Update MSYS2 first, with `pacman -Syu` (run it again until there is nothing left to update): MSYS2 is a rolling distribution, and Natron's package repository is built against the MSYS2 of the day, so an older MSYS2 may not link its static libraries (the `osmesa` archives were built with MSYS2's GCC 16.2.0 on UCRT64 and clang 23.1.6 on CLANGARM64).

Natron is built with CMake and Ninja, in an MSYS2 **UCRT64** shell. On x86-64, `CMakeLists.txt` compiles it for x86-64-v2 (`-march=x86-64-v2 -mtune=generic`), Natron 2.6's minimum processor (SSE4.2), instead of MSYS2's `-march=nocona`. The Windows CI job (`.github/workflows/ci.yml`) installs these packages:

    pacman -S --needed git unzip \
      mingw-w64-ucrt-x86_64-cc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja \
      mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-wget \
      mingw-w64-ucrt-x86_64-boost mingw-w64-ucrt-x86_64-cairo mingw-w64-ucrt-x86_64-fontconfig \
      mingw-w64-ucrt-x86_64-expat mingw-w64-ucrt-x86_64-python \
      mingw-w64-ucrt-x86_64-qt5-base mingw-w64-ucrt-x86_64-pyside2 mingw-w64-ucrt-x86_64-shiboken2 \
      mingw-w64-ucrt-x86_64-python-qtpy mingw-w64-ucrt-x86_64-gtest \
      mingw-w64-ucrt-x86_64-clang mingw-w64-ucrt-x86_64-llvm-tools

(shiboken2 needs clang and llvm-tools; `gtest` is Google Test, required to build the unit tests; without it, configure CMake with `-DNATRON_BUILD_TESTS=OFF`.) For a Qt 6 build (`-DNATRON_QT6=ON`), install the Qt 6 and PySide6 packages instead of `qt5-base`, `pyside2` and `shiboken2`:

    pacman -S --needed mingw-w64-ucrt-x86_64-qt6-base \
      mingw-w64-ucrt-x86_64-pyside6 mingw-w64-ucrt-x86_64-shiboken6

(shiboken6 needs clang and llvm-tools too.) Then, from the Natron source directory:

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
    cmake --build build -j$(nproc)

Useful options (add them to the first `cmake` command): `-DCMAKE_BUILD_TYPE=Debug` or `Release`, `-DNATRON_QT6=ON` (Qt 6 and PySide6, built as C++20; Qt 5 builds are C++17), `-DNATRON_BUILD_TESTS=OFF` (skip the unit tests), `-DNATRON_SYSTEM_LIBS=ON` (use system copies of the libraries in `libs/`).

To run the unit tests, which need the OpenFX IO plug-ins and an OpenColorIO config:

    (cd build && PYTHONLEGACYWINDOWSDLLLOADING=1 PYTHONHOME=$MINGW_PREFIX OFX_PLUGIN_PATH=/path/to/Plugins OCIO=$PWD/../OpenColorIO-Configs/blender/config.ocio ctest -V)

`PYTHONLEGACYWINDOWSDLLLOADING=1` makes MSYS2's Python find its DLLs through `PATH` again, which the tests need: `Tests.exe` is not next to those DLLs, and without it the embedded Python can't import shiboken2.

`cmake --install build --prefix <dir>` installs Natron; `-DNATRON_INSTALL_LAYOUT=PORTABLE` gives the self-contained layout that the release scripts use. See the Maintainer Guide (`Documentation/source/maintainers/building.rst`).

### Windows on ARM64 (CLANGARM64)

Native ARM64 Natron is built the same way in an MSYS2 **CLANGARM64** shell (`C:\msys64\clangarm64.exe`, on a Windows on Arm machine; see [MSYS2 on ARM64](https://www.msys2.org/docs/arm64/)), with clang, libc++ and LLVM's OpenMP runtime instead of gcc, libstdc++ and libgomp. Every package above exists there: use `${MINGW_PACKAGE_PREFIX}-` (here `mingw-w64-clang-aarch64-`) instead of `mingw-w64-ucrt-x86_64-`, and add `${MINGW_PACKAGE_PREFIX}-llvm-openmp` (LLVM's OpenMP runtime, which the plug-ins use), which clang doesn't pull in. The OFX plug-ins must be ARM64 builds in `Contents/Win-arm64` (x64 plug-ins can't be loaded by an ARM64 process): build openfx-io in the same shell for the tests.

MSYS2's `qt5-base` 5.15.19 has a QMutex lost wake-up, which can hang a render thread on ARM64: install the `qt5-base` of Natron's package repository instead (`tools/MINGW-packages/mingw-w64-qt5-base`, built for CLANGARM64 only), which has the fix (the same patch as the MacPorts overlay's `qt5-qtbase`), or build it with `makepkg-mingw -sCLf --nocheck` in that directory and `pacman -U` it. The `windows_arm64.yml` workflow (run by hand, on GitHub's `windows-11-arm` runner) does all this and runs the unit tests.

# Installing with Visual Studio

Building Natron with Visual Studio (MSVC) is not supported or tested: use MSYS2 as described above. The old Visual Studio instructions were removed, since they used Qt 4, Python 3.4 and the copy of expat that `libs/OpenFX/HostSupport` had (it now always uses the system expat). Natron's CI and release builds use MSYS2 only.
