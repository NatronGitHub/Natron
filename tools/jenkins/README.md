Natron Continuous Integration Tools
===================================

Scripts used to build and distribute [Natron](http://www.natron.fr) on Linux, Windows and Mac.

Build environments
==================

The Natron 2.6 releases are built in clean environments, not on long-lived build machines:

 * **Linux:** the Rocky Linux 9 Docker image with the Natron SDK, built by `include/scripts/build-Linux-sdk.sh`. See [tools/docker/README.md](../docker/README.md) to build the image and to launch a build in it. On GitHub Actions, `.github/workflows/linux_sdk.yml` builds the image, `tools/sdk-pins.txt` pins it by its digest, and `.github/workflows/linux_packages.yml` builds the x86_64 and aarch64 portable archives in it and tests them with Natron-Tests.
 * **Windows:** an MSYS2 UCRT64 (or CLANGARM64) environment with the packages of [tools/MINGW-packages](../MINGW-packages/README.md) (`build_installer.yml` sets it up on GitHub Actions).
 * **macOS:** MacPorts with the ports of `tools/MacPorts`, as described in `INSTALL_MACOS.md`, or a clean macOS 14 virtual machine made by [tools/tart](../tart/README.md).

The setup instructions for the INRIA build farm (CentOS 6 machines, the MSYS2 MINGW64/MINGW32 SDK, the `buildmaster.sh` scripts) were removed: they are in the RB-2.5 branch.

Launching a build
=================

`launchBuildMain.sh` does not require any external database, and may be called directly with options from the command line. It is designed to work with the jenkins CI infrastructure.

Example launch command:
```
NATRON_LICENSE=GPL GIT_URL=https://github.com/NatronGitHub/Natron.git GIT_BRANCH=master GIT_COMMIT=f7ee2a2c43bd0de9fc8d3776346408dd4f43426b UNIT_TESTS=true BUILD_NUMBER=1 BUILD_NAME=test COMPILE_TYPE=relwithdebinfo MKJOBS=4 ./launchBuildMain.sh
```

Options
-------

The following options can be passed to `launchBuildMain.sh` as environment variables:

`WORKSPACE`: The absolute path to a directory on the local filesystem were builds are done, external files are downloaded, and builds are archived.

`RELEASE_TAG`: Make a release build. It should be a string "x.y.z" indicating the release number. The corresponding tag is "vx.y.z" in the Natron repository and "Natron-x.y.z" in each of the plugins repository (openfx-io, openfx-misc, openfx-arena, openfx-gmic). Only indicate this to trigger a release.

`SNAPSHOT_BRANCH`: If set and `RELEASE_TAG` is not set, this indicates the branch on which to launch a snapshot from. If `SNAPSHOT_COMMIT` is also set, this will build this specific commit on that branch, otherwise it will build the latest commit on the branch. If `GIT_COMMIT` is set, `GIT_BRANCH` is ignored.

`SNAPSHOT_COMMIT`: If set, this indicate the commit on which to launch a snapshot from. This has to be set in combination with `SNAPSHOT_BRANCH`. If `GIT_COMMIT` is set, `GIT_BRANCH` is ignored.

`UNIT_TESTS`: Run unit tests after build. Value can be "false" or "true" (for compatibility with jenkins).

`NATRON_LICENSE`: Must be `GPL` or `COMMERCIAL`. When GPL is selected, GPL components (such as certain codecs of ffmpeg or demosaic patterns of libraw) will be included. COMMERCIAL builds also leave out openfx-arena's ReadPDF (poppler) and AudioCurve (libsox, which links GPL libraries), and build openfx-gmic with only the G'MIC filters under CeCILL-C. openfx-gmic uses pocketfft (BSD-3-Clause) for its FFT in both licences (openfx-gmic#94): the SDKs don't provide FFTW. `build-plugins.sh` passes the licence to the plug-in repositories that have the option (`-DOFX_LICENSE`: openfx-arena, openfx-gmic, and openfx-misc once it has it), and openfx-io gets the FFmpeg and LibRaw of the licence. COMMERCIAL builds use an LGPL FFmpeg, a LibRaw without the demosaic packs and a libheif without the x264 and x265 encoders: on Windows the packages `natron_ffmpeg-lgpl`, `natron_libraw-lgpl` and `natron_libheif-lgpl` (`tools/MINGW-packages`), plus `natron_libtiff-lgpl` (MSYS2's libtiff without the GPL JBIG-KIT), on macOS the MacPorts subports `ffmpeg-lgpl`, `libraw-lgpl` and `libheif-lgpl` (`tools/MacPorts`, installed in `$SDK_HOME/libexec`), on Linux COMMERCIAL builds are not done yet, and `launchBuildMain.sh` refuses them (the SDK's libheif links x265, its OpenImageIO links the GPL LibRaw, and it has no LGPL FFmpeg: `pkg/ffmpeg.sh` builds one only with `FFMPEG_LGPL=1`). On Windows and macOS, the installer scripts (and, on macOS, `build-plugins.sh`) run `check-commercial-bundle.sh`, which fails a COMMERCIAL build if a bundled binary is or links a GPL library, contains an FFmpeg whose licence is not LGPL 2.1 or later, or a LibRaw with a GPL demosaic pack (#1302, #1177). The Qt modules that are GPL-3 only (Qt Charts, Data Visualization, Network Authorization, Designer, ...) and their PySide modules, which the check rejects too, are left out of every package, GPL or COMMERCIAL (see "Qt modules" below). COMMERCIAL builds are never made in CI, weekly builds or releases (`build_installer.yml` builds GPL only): they are only built by hand, e.g. `tools/tart/natron-build.sh -l COMMERCIAL` on macOS, or `launchBuildMain.sh` with `NATRON_LICENSE=COMMERCIAL` in an MSYS2 UCRT64 shell on Windows. In COMMERCIAL builds, projects that use a left-out node (one of the G'MIC filters that are not under CeCILL-C, ReadPDF, AudioCurve) load without that node.

`COMPILE_TYPE`: The type of build to do, i.e in terms of compilation. Valid values are (`relwithdebinfo`, `release`, `debug`).

Natron is built without a crash reporter: the Breakpad one was removed in 2.6, and sentry-native will replace it (#1183). `DISABLE_BREAKPAD` is obsolete and ignored.

`BITS`: Windows only: Must indicate if this is a 64 or 32 bits build.

`NATRON_DEV_STATUS`: `ALPHA`, `BETA`, `RC`, `STABLE` or `CUSTOM`. This is only useful when doing a release, i.e. if specifying `RELEASE_TAG`.

`NATRON_CUSTOM_BUILD_USER_NAME`: When `NATRON_DEV_STATUS` is `CUSTOM`, tag the build with a specific user/client name that will be displayed within Natron.

`NATRON_BUILD_NUMBER`: When doing a release this is the number of the release (if doing a rebuild).

`NATRON_BUILD_SYSTEM`: obsolete. Natron is built with CMake only (#1181): any value other than `cmake` is an error.

`NATRON_EXTRA_CMAKE_FLAGS`: Optional cmake flags to pass when building Natron with CMake, separated by spaces, e.g. `-DNATRON_FAST_MATH=ON`. The options are listed in `Documentation/source/maintainers/building.rst`.

`BUILD_NAME`: Set this to label the project build. On the slave, the build artifacts are stored for some amount of time in `$WORKSPACE/builds_archive/$BUILD_NAME/$BUILD_NUMBER`.

`BUILD_NUMBER`: A unique number to identify the build (usually incremented at each build). See also `BUILD_NAME`.

`DISABLE_PORTABLE_ARCHIVE`: If set to 1, a portable archive will not be built (Windows and Linux).

`REMOTE_URL`: The host the build artifacts are uploaded to.
This should be consistent with the `REMOTE_URL` value passed to the upload-artifacts project.

`REMOTE_USER`: The name of the user on `REMOTE_URL` that should be used when uploading using rsync.
This should be consistent with the `REMOTE_USER` value passed to the upload-artifacts project.

`REMOTE_PREFIX`: The prefix to upload artifacts to, relative to `REMOTE_USER@REMOTE_URL`'s home dir.
This should be consistent with the `REMOTE_PREFIX_USER` value passed to the upload-artifacts project.

`DEBUG_SCRIPTS`: If set to 1, binaries from previous build with same options are not cleaned so that the scripts can continue the same compilation.

Plug-ins: openfx-misc, openfx-io, openfx-arena and openfx-gmic are always built with their CMake builds (`build-plugins.sh`, function `ofx_cmake_build`; Natron builds the plug-ins with CMake only, #1181), and a checkout without one is an error. They use `-O3` (with `-g` for `relwithdebinfo`); `COMPILE_TYPE=debug` gives `CMAKE_BUILD_TYPE=RelWithDebInfo` with `-O1 -g`, so that the macOS bundles are still made self-contained. On macOS, `-DCMAKE_OSX_DEPLOYMENT_TARGET` is `MACOSX_DEPLOYMENT_TARGET` from `common.sh` (14.0 with #1347). On macOS, a release build without OpenMP (Apple clang without MacPorts' `libomp`) is an error. They download the G'MIC sources into `$WORKSPACE/src`, which is kept across builds.

`NATRON_MACOS_CLANG`: the compiler of the macOS builds, `system` (default) or `macports`. With `system`, Natron and the plug-ins are built with the system (Xcode or Command Line Tools) clang, `/usr/bin/clang++`, when it supports the C++ standard (C++17 with Qt5, C++20 with Qt6) and links with MacPorts' `libomp` (`compiler-common.sh` checks both). `macports` uses a MacPorts `clang-mp-N` instead, for Natron and all the plug-ins (see `INSTALL_MACOS.md`).

`MAGICK7_PREFIX`: Prefix of the ImageMagick 7 that openfx-arena is built with (its `lib/pkgconfig` is put first in `PKG_CONFIG_PATH` for that build). Defaults to `$SDK_HOME/magick7` on Linux (`include/scripts/pkg/imagemagick7.sh`), `$SDK_HOME/lib/ImageMagick7` on macOS (MacPorts' `ImageMagick7 +natron`, from `tools/MacPorts`), and the MSYS2 prefix on Windows (`natron_imagemagick`, from `tools/MINGW-packages`).

`ARENA_ALLOW_ANY_MAGICK`: `build-plugins.sh` stops if the `Magick++` that pkg-config finds for openfx-arena is not Natron's ImageMagick 7 build (version 7, and a Q32 HDRI `libname` or a prefix in `MAGICK7_PREFIX`). Set to 1 to build openfx-arena with that ImageMagick anyway, e.g. ImageMagick 6 (Natron 2.5's; the output of some plug-ins differs, see openfx-arena's `ChangeLog.md`) or a stock Q16 ImageMagick 7.

Qt modules: the packages of the three platforms ship only the Qt modules of `qt-modules.sh` (Core, Gui, Widgets, Network, Concurrent, DBus, PrintSupport, Xml and Qml, the QML engine that libpyside2 links), with the Qt plug-ins and the PySide modules that link no other Qt module and whose Qt libraries are all present (#2311), except the plug-ins of `NATRON_QT_PLUGINS_LEFT_OUT` (the qtimageformats module's: TIFF, WebP, ICNS...; qtbase's PNG, JPEG, GIF and ICO support stays). Natron doesn't use Qt SVG: it is left out, with its image format and icon engine plug-ins. The PySide2 modules are QtCore, QtGui, QtWidgets, QtNetwork, QtConcurrent, QtPrintSupport, QtXml, QtUiTools and QtOpenGLFunctions everywhere, plus QtQml on macOS and Windows, and QtAxContainer on Windows (the Linux SDK builds no QML, nor qtsvg and qtimageformats; the macOS SDK has them because MacPorts' py311-pyside2 depends on them). There is no QtWebEngine (Chromium), QtPdf (PDFium), Qt 3D, Qt Quick, no QML debugging plug-ins, and none of the GPL-3.0-only Qt modules, in either licence: a Python script that imports their PySide module gets an `ImportError`. To ship another module, add it to `qt-modules.sh`, and on Linux to the SDK's `include/scripts/pkg/qt5.sh` (`QT5_REPOSITORIES`) and `pyside2.sh` (`-DMODULES`), then add the notices of what it bundles to the About window (`tools/license`).

`EXTRA_PYTHON_MODULES_SCRIPT`: Path to a python script that should install extra modules with `pip` or `easy_install`.


Upgrading a library on the build machine
=========================================

Linux
-----

The `include/scripts/build-Linux-sdk.sh` script has to be launched. Libraries that already exist with the same version in the `SDK_HOME` will not be built. To decide whether a library should be built or not, the script usually simply tests that a file from the package exists at the beginning of the build section. Top force a rebuild, check in the script to see which file is tested, remove it, and launch the script.

To upgrade a library version, change its version, file name and sha256 in its script in `include/scripts/pkg/`. The SDK downloads each source tarball from the project's own site, and from Natron's mirror on SourceForge (`THIRD_PARTY_SRC_URL` in `common.sh`) only if that fails. After the change, upload the new tarball to the mirror, as described in the Maintainer Guide chapter `Documentation/source/maintainers/sdk-source-mirror.rst`.

To include a new patch, add it in `include/patches/LIBRARY/patch`. Patch and edit the sdk script to run the patch when needed.

To produce a tarball of the SDK on the build-machine (so it can be re-used somewhere), use the `TAR_SDK=1` option before calling the sdk script;
To also upload the sdk to `downloads.natron.fr/Third_Party_Binaries` you may also provide the option `UPLOAD_SDK=1`.

Windows
-------

The libraries come from MSYS2 and from Natron's own MSYS2 packages: see [tools/MINGW-packages/README.md](../MINGW-packages/README.md).


Mac:
----

See `INSTALL_MACOS.md` in the main Natron repository: libraries are handled by macports. To update a Natron-specific package, the MacPorts `Portfile` located in `Natron/tools/MacPorts` can to be updated.


Jenkins
-------

Launching a build manually on the VM on ci-inria:
Set `DEBUG_SCRIPTS` to 1 to keep all elements built and path checked out so that if re-triggering a jenkins.sh
call attempts to re-use an existing build.
```
export DEBUG_SCRIPTS=1 
JOB_NAME="CustomBuild" BUILD_NUMBER=1 GIT_URL=https://github.com/NatronGitHub/Natron.git GIT_BRANCH=master GIT_COMMIT=08f891ceb8b21ce83eb224f8e035d700310580d2 UNIT_TESTS=true NATRON_LICENSE=GPL ./jenkins.sh
```







