Instructions for installing Natron from sources on GNU/Linux
============================================================

This file is supposed to guide you step by step to have a working (compiling) version of Natron on GNU/Linux. Here's the gist of what you need to know:

* It's recommended to use Docker for the easiest hands-off installation method - see [here](#using-docker) for more details
* If you are on Arch Linux or Manjaro, see [this](#arch-linux) for relevant details
* If you are on Fedora or RHEL, see [here](#fedorarhel-based) for specific instructions
* If you are on Debian or a Debian-based system (such as Ubuntu, Linux Mint, KDE Neon, ElementaryOS etc.) see [here](#debian-based) for details
* If you are willing to try the complete installation process, the instructions are below
* Natron is built with **CMake** (see [Build](#build))

0. [Using Docker](#using-docker)
1. [Dependencies](#dependencies)
    - [Installing the full Natron SDK](#installing-the-full-natron-sdk)
        - [Getting the prebuilt SDK](#getting-the-prebuilt-sdk)
        - [Runtime requirements of the Linux binaries](#runtime-requirements-of-the-linux-binaries)
        - [Environment to use the Natron SDK](#environment-to-use-the-natron-sdk)
    - [Installing dependencies from Ubuntu](#installing-dependencies-from-ubuntu)
    - [Installing dependencies manually](#installing-dependencies-manually)
        - [Qt 5.15](#qt-515)
        - [Boost](#boost)
        - [Expat](#expat)
        - [Cairo](#cairo)
        - [PySide2](#pyside2)
        - [Shiboken2](#shiboken2)
        - [QtPy](#qtpy)
2. [Configuration](#configuration)
    - [OpenFX](#openfx)
    - [OpenColorIO-Configs](#download-opencolorio-configs)
    - [Nodes](#nodes)
3. [Build](#build)
4. [Distribution specific](#distribution-specific)
    - [Arch Linux](#arch-linux)
    - [Debian-based](#debian-based)
    - [Fedora/RHEL-based](#fedorarhel-based)
5. [Generating Python bindings](#generating-python-bindings)

# Using Docker

If you have `docker` installed, the installation procedure is very simple. Simply create a directory called `builds`, and then run the following command:

```bash
docker run -it --rm --mount src="$(pwd)/builds",target=/home/builds_archive,type=bind natrongithub/natron-sdk:latest
```

Docker will automatically do the rest for you, and you should have a complete Natron binary in `./builds` (as a tgz archive).

# Dependencies

The dependencies necessary to build and install Natron can either be built specifically for Natron, using the Natron SDK, or installed using packages from the Linux distribution.

## Installing the full Natron SDK

The Natron SDK is used for building the official Natron binaries. The script that builds the whole SDK and installs it in the default location (`/opt/Natron-sdk`, which must be user-writable) can be executed like this:

```
cd tools/jenkins
include/scripts/build-Linux-sdk.sh
```

It puts build logs and the list of files installed by each package in the directory `/opt/Natron-sdk/var/log/Natron-Linux-<arch>-SDK`, where `<arch>` is `x86_64` or `aarch64`.

The official Linux binaries are built with the Rocky Linux 9 SDK (`ROCKY=9`). It uses GCC 14 from `gcc-toolset-14`, Python 3.11, Qt 5.15.19, PySide2/Shiboken2 5.15.19 (built from source with EPEL's libclang 19), and librsvg 2.58 (built with Rust from `rust-toolset`). It doesn't build the Qt installer framework: the Linux releases are portable archives. It builds natively on x86_64 and aarch64: the Docker image is built by `tools/docker/natron-sdk-rockylinux/build.sh [amd64|arm64]` (see `tools/docker/README.md`). The `Linux SDK` GitHub workflow (`.github/workflows/linux_sdk.yml`) builds the Rocky Linux 9 image for both architectures and publishes it as `ghcr.io/natrongithub/natron-sdk-rockylinux9`; `tools/sdk-pins.txt` pins one image of each architecture by its digest, and the `Linux packages` workflow (`.github/workflows/linux_packages.yml`) builds and tests the portable archives in that image. The same scripts build the Qt 6 SDK of RB-2.7's builds with `SDK_FLAVOUR=qt6`: Python 3.13, Qt 6.12.1 (only its `qtbase` and `qttools` repositories) and PySide6 6.12.1, in `/opt/Natron-sdk/qt6`, tagged `qt6-<key>-...` and pinned by the `RB-2.7 linux-qt6-<arch>` lines; its archives are `natron-sdk-linux-qt6-<arch>-...`.

Some packages have Natron-specific patches (in `tools/jenkins/include/patches`). Take a look at the SDK script to see which patches are applied to each package, and what configuration options are used.

To update the SDK, pull the latest changes to the script and run it again.

The release scripts (`tools/jenkins/launchBuildMain.sh`) build Natron with CMake, from the SDK; extra CMake options go in `NATRON_EXTRA_CMAKE_FLAGS`.

### Getting the prebuilt SDK

Building the SDK takes many hours. The prebuilt one is two downloads (see "The SDK releases" in `Documentation/source/maintainers/github-builds.rst`):

1. OSMesa and LLVM: `osmesa-install-osmesa-mesa-<Mesa>-llvm-<LLVM>-r<N>-linux-<arch>.tar.xz` from the [osmesa-install releases](https://github.com/devernay/osmesa-install/releases), checked with its `SHA256SUMS`; Natron pins `osmesa-mesa-25.0.7-llvm-19.1.7-r3`. Link it with its `link-flags.txt`, which includes `-lz`: it needs the system's zlib (`libz.so.1`, for Mesa's shader cache, compiled in but off). The Natron SDK archive below has its own OSMesa and LLVM (the same versions, built by `tools/jenkins/include/scripts/pkg/osmesa.sh` in `/opt/Natron-sdk/osmesa` and `/opt/Natron-sdk/llvm`), so this download is only needed for builds outside that SDK.
2. The Natron SDK: `<id>.tar.zst` of the [linux-sdk release](https://github.com/NatronGitHub/Natron/releases/tag/linux-sdk), where `<id>`, `natron-sdk-linux-<arch>-<key>-<YYYYMMDD>-<run>` (`<arch>` is `x86_64` or `aarch64`), is the SDK id of the `RB-2.6 linux-<arch>` line of `tools/sdk-pins.txt`: the `/opt/Natron-sdk` of the SDK image that this line pins by its digest (also tagged `ghcr.io/natrongithub/natron-sdk-rockylinux9:<key>-<YYYYMMDD>-<run>-<amd64|arm64>`). The release keeps the SDKs of the last 30 days, always the two newest of each arch, and every SDK that a maintained branch or a release pins. The SDK only works at `/opt/Natron-sdk` (its prefix is built into its files), in Rocky Linux 9 (or the image itself, which CI uses).

The commands below download and unpack the SDK, then start a Rocky Linux 9 container that uses it. They use `gh`, which needs a token (`gh auth login`). Without one, download `https://github.com/NatronGitHub/Natron/releases/download/linux-sdk/<asset>` for the archive (or its `.partaa`, `.partab`, ... joined with `cat`) and its `.sha256`, and check it with `sha256sum -c`.

```
tool=.github/workflows/sdk_release.sh   # in a Natron checkout
id=$(awk '$1 == "RB-2.6" && $2 == "linux-x86_64" {print $3}' tools/sdk-pins.txt)   # the SDK that RB-2.6 pins
"$tool" -R NatronGitHub/Natron download linux-sdk "$id.tar.zst" sdk   # joins the parts, checks the .sha256
mkdir sdk/root && zstd -dc "sdk/$id.tar.zst" | tar -xf - -C sdk/root
docker run --rm -it -v "$PWD/sdk/root/opt/Natron-sdk:/opt/Natron-sdk" rockylinux/rockylinux:9 \
    bash -c '/opt/Natron-sdk/natron-sdk-setup.sh && . /opt/Natron-sdk/natron-sdk-env.sh && exec scl enable gcc-toolset-14 bash'
```

`natron-sdk-setup.sh` installs the system packages of the image (`natron-sdk-rpms.txt`: `gcc-toolset-14`, the `-devel` packages, ..., with their versions; the current ones if dnf no longer has those), `natron-sdk-env.sh` sets the environment of the image, the build runs under `scl enable gcc-toolset-14` as in CI, and `natron-sdk.txt` gives the SDK id, the image's tag and digest, and the commit and run that published it. The container and its packages move: for a reproducible build, use the pinned image itself, `ghcr.io/natrongithub/natron-sdk-rockylinux9@sha256:<digest>` (the digest of `natron-sdk.txt`, or of the `RB-2.6 linux-<arch>` line of `tools/sdk-pins.txt`); the image is public, so `docker pull` needs no login.

### Runtime requirements of the Linux binaries

The official Linux binaries are built on Rocky Linux 9 with the Natron SDK. They bundle the SDK libraries: Qt, Python, Boost, OpenImageIO, OpenColorIO, OpenEXR, FFmpeg, LibRaw, and so on. They never bundle the following system libraries, which must be installed on the system that runs Natron:

- glibc 2.34 or later: libc, libm, libdl, libpthread, librt and ld-linux.
- libstdc++ and libgcc_s from GCC 11 or later. On Rocky Linux 9 these are the system ones. Natron is compiled with a newer GCC, from `gcc-toolset`, but the libstdc++ symbols that are newer than GCC 11 are linked statically, from `libstdc++_nonshared.a`, so the binaries only need the system libstdc++.
- libgomp (OpenMP runtime), from GCC 11 or later. It is a separate package (`libgomp` on RHEL/Rocky, `libgomp1` on Debian/Ubuntu). Most systems have it, but minimal images such as `rockylinux:9-minimal` don't.
- libGL from GLVND (libGL, libEGL, libGLX, libGLdispatch, libOpenGL), and an OpenGL driver.
- The X11 client libraries, at least as recent as those of Rocky Linux 9.0 (libX11 1.7.0, libxcb 1.13.1): libX11, libX11-xcb, libXext, libXrender, libXau, libXdmcp and the other libX\* libraries, the core libxcb (libxcb.so.1), libSM and libICE. Qt's X11 platform plug-in (`libqxcb.so`) needs them. As in the [AppImage excludelist](https://github.com/AppImageCommunity/pkg2appimage/blob/master/excludelist), libX11, libX11-xcb and libxcb must be the system's: a bundled libX11 needs symbols of the matching libxcb, libX11-xcb must match libX11, and the system's Mesa needs symbols of its own libxcb. The other xcb libraries that Qt needs are bundled, from Rocky Linux 9, with their MIT/X11 licences in `docs/licenses/`: the libxcb extension libraries (glx, randr, render, shape, shm, sync, xfixes, xinerama, xinput, xkb), the xcb-util libraries (libxcb-util, libxcb-icccm, libxcb-image, libxcb-keysyms, libxcb-render-util), libxkbcommon and libxkbcommon-x11, since a desktop doesn't always have them all. libxkbcommon reads the system's keyboard layouts from `/usr/share/X11/xkb`.
- ALSA (libasound), for Qt Multimedia.

Other libraries are not required, but they are never bundled either: when the system has them, they are used from the system, because they must match its drivers or services. A headless render node doesn't need them:

- the rest of GLVND (libGLESv1_CM, libGLESv2), libdrm and libdrm\_\*, Mesa's libgbm and libglapi, and libxcb-dri2 and libxcb-dri3: the system's OpenGL drivers use them, and an older bundled copy would break those drivers;
- systemd's libudev (it reads the running udev's database, whose format follows the system's udev) and libselinux;
- the GPU drivers' libraries: libcuda, NVIDIA's libnvidia-\* and libnvcuvid, and the OpenCL vendor drivers (ICDs: libamdocl\*, libigdrcl, libintelocl, libMesaOpenCL, libRusticlOpenCL, libpocl). The OpenCL ICD loader only opens the ICDs listed in `/etc/OpenCL/vendors/*.icd`, so a bundled copy would never be used. The ICD loader itself, libOpenCL.so.1 (ocl-icd or the Khronos OpenCL-ICD-Loader), is not in this list, since a default EL9 or Ubuntu install doesn't have it: it is bundled when a bundled file needs it (none does today).
- the drivers' libraries that the hardware video encoders of the bundled FFmpeg load when they are used: libcuda and libnvidia-encode (NVENC, from NVIDIA's driver 570 or later), libamfrt64 (AMF, from AMD's proprietary driver), and libmfx-gen (QSV, Intel's oneVPL GPU runtime, for Intel GPUs from the 11th-generation Core processors on; it uses the system's libva and Intel's media driver (iHD)) or libmfxhw64 (the older Intel Media SDK runtime, which doesn't work with Natron's FFmpeg, see below). FFmpeg links none of them, so Natron runs without them, and an encoder whose driver is missing fails when the render opens it. libvpl, Intel's dispatcher, which loads libmfx-gen, is bundled.

These are the system libraries of openfx's `Support/include/linuxCheckBundle.sh`, which checks the OFX plug-in bundles, plus the X11 and ALSA libraries and the hardware encoders' libamfrt64, libmfx-gen and libmfxhw64.

Everything else comes from the SDK and is bundled. In particular, Python's `crypt` module (deprecated since Python 3.11) is not included: it needs libcrypt.so.2, which Debian and Ubuntu don't have. libva (VA-API) is neither bundled nor needed by the bundled files: the SDK image has no libva-devel, so the SDK's FFmpeg is built without VA-API (and `checkBundle` would fail if a bundled file needed the system's libva). The QSV encoders don't need FFmpeg's VA-API either: Intel's oneVPL GPU runtime opens the GPU itself, through the system's libva. Without VA-API, they don't work with the older Intel Media SDK runtime (libmfxhw64, the only one for Intel GPUs before the 11th-generation Core processors), which needs FFmpeg to open the GPU through VA-API. A bundled libva would only find the VA-API drivers at the paths of the distribution it was built on.

`tools/jenkins/build-Linux-installer.sh` checks this (`checkBundle`, on the portable tree). It fails if:
- the directory doesn't exist or contains no ELF file;
- one of the system libraries above is bundled;
- an ELF file needs (DT_NEEDED) a library that is neither bundled nor one of the system libraries above;
- a bundled binary needs a symbol version of a system library that is newer than Rocky Linux 9.0 provides, as found by `objdump -p` (Version References): GLIBC_2.34, GLIBCXX_3.4.29, CXXABI_1.3.13, GCC_7.0.0 on x86_64 or GCC_11.0 on aarch64, GOMP_5.0.1 and OMP_5.0.1. Later EL9 updates of glibc define a few GLIBC_2.35 symbols, backported from glibc 2.35: a binary that needs them would not run on older EL9 systems;
- a bundled binary needs a version of these libraries without a number, such as GLIBC_PRIVATE or GLIBC_ABI_DT_RELR (glibc 2.36 and later), except libstdc++'s CXXABI_TM_1 and CXXABI_FLOAT128.

It then runs openfx's `Support/include/linuxCheckBundle.sh` (from `libs/OpenFX`, if it has it) on the OFX plug-in bundles of the portable tree, which also checks their rpaths.

### Environment to use the Natron SDK

Once the SDK is built, you should set your environment in the shell from which you execute or test Natron, to make sure that the Natron SDK is preferred over any other system library:

```
. path_to_Natron_sources/tools/utils/natron-sdk-setup-linux.sh
```

This must be done in every shell/terminal where you intend to compile and/or run Natron.

## Installing dependencies from Ubuntu

The Linux job of the [GitHub Actions CI](https://github.com/NatronGitHub/Natron/actions/workflows/ci.yml)
(`.github/workflows/ci.yml`) installs the dependencies and builds Natron and the tests on Ubuntu 24.04:
read it for the exact package list and build commands.
You can use it as a reference, but the resulting binaries are not guaranteed to be fully functional.

## Installing dependencies manually

### Qt 5.15

For Qt 5, you'll need the qtbase libraries. You can usually get them from your distribution's package manager.

Alternatively, you can build it from source, using the tarballs of Qt 5.15.19 (the version of the Natron SDK) from [Qt download](https://download.qt.io/archive/qt/5.15/5.15.19/submodules) or the [KDE fork](https://invent.kde.org/qt/qt/qtbase/-/tree/kde/5.15).

### Boost

Natron requires `boost serialization` to compile.
You can download boost with your package manager.
Alternatively, you can install boost from [boost download](https://www.boost.org/users/download/).

### Expat

You can download it with your package manager.
The package depends on your distribution.

### Cairo

You can download it with your package manager.

### PySide2

Natron uses PySide2 for Python 3 with Qt 5.

### Shiboken2

Natron uses Shiboken2 for Python 3 with Qt 5. The generator binary (`shiboken2`) and the headers are required too.

### QtPy

Abstraction layer for PyQt5/PyQt6/PySide2/PySide6. Install it with your distribution's package manager, or with pip:

```
pip install qtpy
```

# Configuration

### OpenFX

Natron uses the OpenFX API: before building, make sure that its submodule is up to date.

In the Natron source directory, run:

```
git submodule update --init --recursive
```

### Download OpenColorIO-Configs

The OCIO configs are not in the Natron repository: they are the archive of a `Natron-v<version>` tag of [NatronGitHub/OpenColorIO-Configs](https://github.com/NatronGitHub/OpenColorIO-Configs/tags), the version that this source tree uses. In a git clone of Natron, from its root, this command downloads that archive and unpacks it into `OpenColorIO-Configs`, with wget or curl:

```
.github/workflows/download_test_data.sh ocio OpenColorIO-Configs
```

The script is only in a git clone (source archives leave out `.github`). From a source archive, download instead the `.tar.gz` archive of the latest `Natron-v<X.Y>` or `Natron-v<X.Y>_r<N>` tag of the [tags page](https://github.com/NatronGitHub/OpenColorIO-Configs/tags) for your Natron version X.Y, unpack it at the root of the source tree, and rename its folder `OpenColorIO-Configs`.

***note:*** In order to reclaim disk space, you may keep only the following subfolders: natron and nuke-default, which Natron bundles, and blender, which the tests use (Natron no longer bundles it). This command removes everything else, in any POSIX shell:

```
cd OpenColorIO-Configs && find . -mindepth 1 -maxdepth 1 ! -name blender ! -name natron ! -name nuke-default -exec rm -rv {} +
```

### Nodes

Natron's nodes are contained in separate repositories. To use the default nodes, you must also build the following repositories:

- [NatronGitHub/openfx-misc](https://github.com/NatronGitHub/openfx-misc)
- [NatronGitHub/openfx-io](https://github.com/NatronGitHub/openfx-io)


You'll find installation instructions in the README of both these repositories. Both openfx-misc and openfx-io have submodules as well. Natron builds the plug-ins with CMake only (`tools/jenkins/build-plugins.sh`).

Plug-ins can be installed in `/usr/OFX/Plugins` on Linux, or in a directory named `Plugins` in the parent directory of the directory where the binary lies, for example:

```
bin/
    Natron
Plugins/
    IO.ofx.bundle
```

# Build

Natron is built with CMake (3.21 or later) and Ninja (the `ninja-build` package on Debian, Ubuntu, Fedora and RHEL, `ninja` on Arch Linux). The distribution package is recent enough on Ubuntu 22.04 and later, Debian 12 and later, Fedora, and RHEL/Rocky/Alma 8.8 and later and 9 (`dnf install cmake`). On older systems, install a newer CMake with `pip install cmake` (in a virtual environment or with `--user`), or from https://cmake.org/download/ (or Kitware's APT repository on Ubuntu).

From the Natron source directory:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j$(nproc)
```

This is what the Linux CI job does on Ubuntu 24.04 (see `.github/workflows/ci.yml`); see [Debian-based](#debian-based) for the packages it installs.

Useful options (add them to the first `cmake` command):

- `-DCMAKE_BUILD_TYPE=Debug`, `Release` or `RelWithDebInfo` (the default).
- `-DNATRON_QT6=ON` builds with Qt 6 and PySide6 instead of Qt 5 and PySide2, as C++20 (Qt 5 builds are C++17). See [Debian-based](#debian-based) and [Arch Linux](#arch-linux) for the Qt 6 packages.
- `-DNATRON_BUILD_TESTS=OFF` skips the unit tests. They need Google Test 1.14 or later (googletest, with its CMake config): `libgtest-dev` on Ubuntu 24.04 or later, `gtest-devel` on Fedora and RHEL 10 (EPEL), `gtest` on Arch Linux. Ubuntu 22.04 (1.11), Debian 12 (1.12) and RHEL 9 (EPEL: 1.11) are too old: build without the tests, or install a newer googletest from source and add its prefix to `CMAKE_PREFIX_PATH`.
- `-DNATRON_SYSTEM_LIBS=ON` uses the system copies of the libraries that Natron otherwise builds from `libs/`.
- `-DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_COMPILER=clang` builds with Clang.

To run the unit tests, which need the OpenFX IO plug-ins and an OpenColorIO config:

```
(cd build && OFX_PLUGIN_PATH=/path/to/Plugins OCIO=$PWD/../OpenColorIO-Configs/blender/config.ocio ctest -V)
```

The tests open windows: on a machine without a display, run them under `xvfb-run` (package `xvfb`), as the CI job does: `xvfb-run --auto-servernum ctest -V` (CI also starts the openbox window manager, package `openbox`: from `build/`, `xvfb-run -a ../.github/workflows/with-window-manager.sh ctest -V`).

To install, run `cmake --install build --prefix /usr/local` (or another prefix). The default layout is the usual Unix one (`bin/`, `share/`); `-DNATRON_INSTALL_LAYOUT=PORTABLE` gives the self-contained layout that the release scripts use. See the Maintainer Guide (`Documentation/source/maintainers/building.rst`) for details.

# Distribution specific

## Arch Linux

On Arch Linux, there are two tested methods of compiling Natron: using the AUR or via manual compiling.

### If using AUR

Simply run the command below:

```
yay -S natron-compositor
```

### If compiling manually

First, install build dependencies. You can install GCC, Expat and Boost directly from the Arch Linux official repositories, like so:

```
sudo pacman -S expat boost-libs gcc
```

You will also need additional Boost libraries, cairo, and Qt5 (provided by PySide2). They can be installed with the following command:

```
sudo pacman -S cmake ninja boost cairo pyside2 python-pyqt gtest
```

(`gtest` is Google Test, required to build the unit tests.)

For a Qt 6 build (`-DNATRON_QT6=ON`), install `qt6-base pyside6 shiboken6 python-qtpy` instead of `pyside2 python-pyqt`.

Then, clone Natron's repo:

```
git clone https://github.com/NatronGitHub/Natron && cd Natron
```

Update submodules:

```
git submodule update --init --recursive
```

Build it with CMake, as described in [Build](#build):

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j$(nproc)
```

The binaries will be found in the `build/App` folder. In order to launch Natron after compiling, simply do `./build/App/Natron`, and you can then start using Natron!


## Debian-based

Installing dependencies using `apt-get` or `apt` should work on
any Debian-based distribution.

For Ubuntu 24.04 (Python 3.12, Qt 5.15), these are the packages that the Linux CI job installs (`.github/workflows/ci.yml`), plus `cmake`, which the GitHub runner already has:

```
sudo apt install build-essential cmake ninja-build libboost-serialization-dev libboost-system-dev libexpat1-dev libcairo2-dev \
  qt5-qmake qtbase5-dev qtdeclarative5-dev \
  python3-dev libshiboken2-dev libpyside2-dev python3-pyside2.qtwidgets python3-qtpy \
  clang libgtest-dev
```

(`qt5-qmake` is needed by Qt 5's CMake files, which refer to it. `libgtest-dev` is Google Test, required to build the unit tests; without it, configure CMake with `-DNATRON_BUILD_TESTS=OFF`.)

For a Qt 6 build (`-DNATRON_QT6=ON`), replace the Qt 5 and PySide2 packages with the Qt 6 and PySide6 ones. Ubuntu 24.04 has no PySide6/Shiboken6 packages: they start with Ubuntu 26.04. On Ubuntu 26.04 (no `libboost-system-dev` there: Boost.System is header-only since Boost 1.89):

```
sudo apt install build-essential cmake ninja-build libboost-serialization-dev libexpat1-dev libcairo2-dev \
  qt6-base-dev \
  python3-dev libshiboken6-dev shiboken6 libpyside6-dev python3-pyside6.qtwidgets python3-qtpy \
  clang libgtest-dev
```

For Ubuntu 22.04 using Python 3.10 and Qt 5.15, install the required dependencies (its googletest is too old for the unit tests: configure with `-DNATRON_BUILD_TESTS=OFF`, see [Build](#build)):

```
sudo apt install build-essential cmake ninja-build libboost-serialization-dev libboost-system-dev libexpat1-dev libcairo2-dev qt5-qmake qtbase5-dev python3-dev libshiboken2-dev libpyside2-dev python3-pyside2.qtwidgets python3-qtpy
```

For Debian 12, install the following packages instead (its googletest is too old for the unit tests: configure with `-DNATRON_BUILD_TESTS=OFF`, see [Build](#build)):

```
sudo apt install build-essential cmake ninja-build qtbase5-dev libboost-serialization-dev libboost-system-dev libexpat1-dev libcairo2-dev python3-dev python3-pyside2.qtwidgets libpyside2-dev libshiboken2-dev
```

For most Debian/Ubuntu-based systems, install the required packages:

```
sudo apt install build-essential cmake ninja-build qtbase5-dev libboost-serialization-dev libboost-system-dev libexpat1-dev libcairo2-dev python3-dev python3-pyside2.qtwidgets libpyside2-dev libshiboken2-dev libgtest-dev
```

Get Natron:

```
git clone https://github.com/NatronGitHub/Natron && cd Natron
git submodule update --init --recursive
.github/workflows/download_test_data.sh ocio OpenColorIO-Configs
```

Build:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j$(nproc)
(cd build && ctest)
```

## Fedora/RHEL-based

Instructions for Fedora, Red Hat Enterprise Linux and derivatives. You can use either the dnf or yum package managers

On RHEL and derivative distributions you need the EPEL repository, and the repository that has `ninja-build`: CodeReady Builder on RHEL 9 and its derivatives (`dnf config-manager --set-enabled crb` on Rocky Linux and AlmaLinux, `subscription-manager repos --enable codeready-builder-for-rhel-9-$(arch)-rpms` on RHEL), PowerTools on RHEL 8 and its derivatives (`dnf config-manager --set-enabled powertools` on Rocky Linux and AlmaLinux, `subscription-manager repos --enable codeready-builder-for-rhel-8-$(arch)-rpms` on RHEL):

``` yum install epel-release ``` or ``` dnf install epel-release ```

Install required packages:

```
yum install cmake ninja-build fontconfig-devel gcc-c++ expat-devel python-pyside2-devel shiboken2-devel qt5-qtbase-devel boost-devel pixman-devel cairo-devel gtest-devel
```
or
```
dnf install cmake ninja-build fontconfig-devel gcc-c++ expat-devel python-pyside2-devel shiboken2-devel qt5-qtbase-devel boost-devel pixman-devel cairo-devel gtest-devel
```

Then build with CMake, as described in [Build](#build). On RHEL 9 and derivatives, EPEL's googletest (1.11) is too old for the unit tests: configure with `-DNATRON_BUILD_TESTS=OFF`.

# Generating Python bindings

There is nothing to do by hand: the CMake build runs Shiboken (`shiboken2` with Qt 5, `shiboken6` with Qt 6) on `Engine/typesystem_engine.xml` and `Gui/typesystem_natronGui.xml` during the build (see the Maintainer Guide, `Documentation/source/maintainers/python-bindings.rst`).
