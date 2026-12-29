# Contents of the `tools` Directory

This directory contains various tools to help building and maintaining Natron.

- **MacPorts**
  
  Repository for Natron-specific ports for MacPorts. Some ports are not in MacPorts (e.g. openimageio), some have extra patches that fix specific issues (licensing, universal builds, etc.). Next to each `Portfile`, we always store the original MacPorts `Portfile.orig` and the `Portfile.patch` to apply. The `check.sh` script helps checking which `Portfile`s have to be updated after a `sudo port selfupdate`; `check_overlays.py` (in this directory) reports them without `port selfupdate`, from a sparse clone of upstream.

- **genStaticDocs.sh**

  This is the script used to generate the HTML documentation which is shippend with Natron binaries. This script is executed by the jenkins scripts, but it can also be used to preview the result while writing documentation.
  
  The script requires Python 3.6 or later (set `PYTHON` to choose the interpreter) and GNU sed (`gsed` on macOS); it converts the exported Markdown with `md2rst.py`, next to it. Building the HTML requires [Sphinx](https://www.sphinx-doc.org/). The script regenerates the plug-in pages, the node group pages, `_nodes.rst` and `_prefs.rst`, and writes the plug-ins' install path as the macOS application's. The Preferences export it uses describes no machine: the preferences whose tooltips give this machine's values (thread count, RAM, cache and plug-in locations) get neutral texts, and the GPU device checkboxes are left out. Run it on macOS or Linux: it doesn't recognize Windows plug-in paths.
  
  For example, on macOS, if a Natron snapshot or release is installed as `/Applications/Natron.app`, The static docs can be generated in the `html` subdirectory with the following commands:
  ```
  cd <Natron source directory>/Documentation
  natron="/Applications/Natron.app"
  env FONTCONFIG_FILE="$natron/Contents/Resources/etc/fonts/fonts.conf" \
  OCIO="$natron/Contents/Resources/OpenColorIO-Configs/natron/config.ocio" \
  OFX_PLUGIN_PATH="$natron/Contents/Plugins" \
  NATRON_PLUGIN_PATH="$natron/Contents/Plugins/PyPlugs" \
  bash ../tools/genStaticDocs.sh "$natron/Contents/MacOS/NatronRenderer" /var/tmp/natrondocs .
  sphinx-build -b html source html
  ```

- **jenkins**

  The release build scripts: `launchBuildMain.sh` checks out, builds and packages Natron and the plug-ins (the macOS DMG, the Linux portable archive, the Windows installer, `<name>-Setup.exe` (Inno Setup), and portable zip, two separate downloads), and runs the unit tests. See [jenkins/README.md](jenkins/README.md).

  `./include/scripts/build-Linux-sdk.sh` builds and installs all the Natron dependencies of the Linux SDK to `/opt/Natron-sdk`, which must be a user-writable directory. It is normally run inside the Rocky Linux 9 Docker image (see **docker** below).

  On Windows, the SDK is MSYS2's UCRT64 environment with the packages of **MINGW-packages** (see below).

- **docker**

  Contains the tools to build the Rocky Linux Docker image with the Natron Linux SDK (`natron-sdk-rockylinux`). A build is launched with `docker run` on that image. See [docker/README.md](docker/README.md).

- **tart**

  Builds Natron for macOS in a clean macOS 14 virtual machine on an Apple Silicon Mac. See [tart/README.md](tart/README.md).

- **MINGW-packages**

  Natron's own MSYS2 packages, built in the UCRT64 environment, for the plug-ins and the Windows installer: only what MSYS2 doesn't provide in the form Natron needs (FFmpeg built GPL 2.0 or later and LGPL, LibRaw with and without the GPL demosaic packs, OpenImageIO built against that LibRaw, LGPL builds of libheif and libtiff for COMMERCIAL builds, SeExpr, a static ImageMagick 7, OSMesa, patched FreeType and Qt 5 qtbase that replace MSYS2's, and the build-deps meta-packages). The Inno Setup script of the installer is in `jenkins/include/natron-setup`. See [MINGW-packages/README.md](MINGW-packages/README.md) for the list, and for how to rebuild and publish the package repository.

  `check_overlays.py` (in this directory) reports the packages whose upstream PKGBUILD changed, and those that MSYS2's packages would replace, together with the MacPorts overlay.

  A patch that the three SDKs apply (MacPorts' `files/`, these packages, and `jenkins/include/patches/` for Linux) has a copy in each, under one name: `check_patch_copies.py` (in this directory, run by CI through `test_check_patch_copies.py`) fails when the copies' changes differ, so edit every copy. It compares every patch name found more than once, also inside one tree (MacPorts' opencolorio and opencolorio1 share patches): a generic name used by two unrelated ports needs a rename or an entry in its `KNOWN_DIFFERENCES`.

- **license**

  This directory contains license files for Natron and all its dependencies (including the plugins dependencies). Natron and its plug-ins are licensed under the GPL 2.0 or later. The binary packages distributed by the Natron developers also contain components under the GPL 3.0, the LGPL 3.0 and the Apache 2.0 licence, so they are distributed under the GPL 3.0 as a whole (for example LibRaw's AMaZE demosaic pack, libheif, OpenSSL 4, and GNU Readline on Linux); every bundled GPL component must allow the GPL 3.0 (GPL 2.0 or later, or GPL 3.0). Natron could be distributed with another licence (LGPL or commercial), if the code owners allow it: the COMMERCIAL builds leave out the GPL components (they use the LGPL versions of FFmpeg and LibRaw, and no poppler).
  
  These files are included by `Gui/GuiResources.qrc` in the Natron sources, and are available through the About window in Natron.
  
- **mkTarballs.sh**

  A script to make tarballs of Natron and plugins sources (probably needs to be updated or fixed).
  
- **normalize**

  Checks, or fixes with `--modify`, that the `SIGNAL()`/`SLOT()` strings of Natron's own code are normalized (`QMetaObject::normalizedSignature()`). The Linux CI job and the pre-commit hook run `normalize.py` (the Qt 5 rules by default, Qt 6's with `--qt=6`, in standard Python); the C++ program, built with the tests, is its reference. See [normalize/README.md](normalize/README.md).

- **uncrustify**

  Configuration file for [uncrustify](http://uncrustify.sourceforge.net/). Unfortunately, uncrustify also breaks things, so the source code needs to be fixed after running it:
  - run uncrustify first
  
    `uncrustify -c tools/uncrustify/uncrustify.cfg --replace */*.cpp */*.h`

  - fix the output of uncrustify using the provided sed script

    `sed -f tools/uncrustify/uncrustify-post.sed -i .bak */*.cpp */*.h`

  - normalize the signals and slots

    `python3 tools/normalize/normalize.py --modify $(.git-hooks/pre-commit --dirs)`

- **utils**

  A few more maintenance utilities:
  
  - `fixpngs.sh` removes any date reference from the PNGs in the source tree, and also runs [optipng](http://optipng.sourceforge.net/)
  
  - `generate_glad.sh` generates the glad source files for properly handling the OpenGL extensions.
  
  - `sourceCleanup.py` fixes the source files generated by Shiboken for the Python bindings, and `sourceList.py` lists them. The CMake build runs both.

- **valgrind**

  [valgrind](http://valgrind.org/) suppression files.
  
  The Linux package scripts run the unit tests under valgrind with the suppression file `jenkins/include/natron/valgrind.supp`, and fail on any error outside it.
