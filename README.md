# Natron

[![License: GPL 2.0 or later](https://img.shields.io/badge/license-GPL--2.0--or--later-blue.svg)](https://github.com/NatronGitHub/Natron/blob/master/LICENSE.txt) [![Contributor Covenant](https://img.shields.io/badge/Contributor%20Covenant-v1.4%20adopted-ff69b4.svg)](CODE_OF_CONDUCT.md) [![CI](https://github.com/NatronGitHub/Natron/actions/workflows/ci.yml/badge.svg?branch=RB-2.6)](https://github.com/NatronGitHub/Natron/actions/workflows/ci.yml) [![Documentation Status](https://readthedocs.org/projects/natron/badge/?version=rb-2.6)](https://natron.readthedocs.io/en/rb-2.6/) [![Packaging status](https://repology.org/badge/tiny-repos/natron.svg)](https://repology.org/project/natron/badges) [![OpenHub](https://www.openhub.net/p/natron/widgets/project_thin_badge?format=gif&ref=Thin+badge)](https://www.openhub.net/p/Natron)

---

Natron is a free, open-source video compositor, similar in functionality to Adobe After Effects, Foundry's Nuke, or Blackmagic Fusion. Its source code is licensed under the GNU GPL 2.0 or later. The binary packages distributed by the Natron developers also contain components under the GPL 3.0, the LGPL 3.0 and the Apache 2.0 licence, so they are distributed under the GPL 3.0 as a whole. It is portable and cross-platform (GNU/Linux, macOS, and Microsoft Windows).

- Website: https://natrongithub.github.io
- Source code: https://github.com/NatronGitHub/Natron
- Source code of the binary packages and of everything they bundle: see `SOURCES.txt` in each package. It is on [SourceForge](https://sourceforge.net/projects/natron/files/Third_Party/Sources/), and, for the weekly and release packages that name GitHub in their `SOURCES.txt`, on GitHub too, as the assets of the [natron-sources](https://github.com/NatronGitHub/Natron/releases/tag/natron-sources) release (for a release `vX.Y.Z`, of the release `sources-vX.Y.Z`) and of the `natron-sources-upstream-<N>` releases.
- Forum: https://discuss.pixls.us/c/software/natron
- Discord: https://discord.gg/cpMj5p3Fv5
- User documentation: https://natron.readthedocs.io/

## Help wanted

Natron is looking for developers and maintainers! You can help develop and maintain Natron if you have the following skills:

- [Git](https://en.wikipedia.org/wiki/Git) and [GitHub](https://en.wikipedia.org/wiki/GitHub)
- [C++](https://en.wikipedia.org/wiki/C%2B%2B) (Natron is compiled as [C++17](https://en.wikipedia.org/wiki/C%2B%2B17) with Qt 5 and as [C++20](https://en.wikipedia.org/wiki/C%2B%2B20) with Qt 6)
- [Design patterns](https://en.wikipedia.org/wiki/Software_design_pattern)
- [Qt](https://www.qt.io/) (Natron builds with Qt5; Qt6 support is in progress, see the Maintainer Guide)
- Basic knowledge of [OpenGL](https://en.wikipedia.org/wiki/OpenGL)
- Basic knowledge of [Python](<https://en.wikipedia.org/wiki/Python_(programming_language)>)

For more information, see the "Contributing" section below.

If you are willing to help, please contact the development team on the [pixls.us Natron forum](https://discuss.pixls.us/c/software/natron).

## Features

- 32-bit floating-point linear color processing pipeline.
- Color management handled by [OpenColorIO](https://opencolorio.org/).
- Dozens of video and image formats supported such as: H264, DNxHR, EXR, DPX, TIFF, JPG, PNG through [OpenImageIO](https://github.com/AcademySoftwareFoundation/OpenImageIO) and [FFmpeg](https://ffmpeg.org/).
- Support for many free, open-source, and commercial OpenFX plugins. Natron implements the OpenFX 1.4 host API with the Natron and Nuke extensions; it is built with the OpenFX 1.5.1 headers, but the features added in OpenFX 1.5 are not supported yet. Those marked with (+) are included in the binary releases.
  - [OpenFX-IO](https://github.com/NatronGitHub/openfx-io) (+)
  - [OpenFX-Misc](https://github.com/NatronGitHub/openfx-misc) (+)
  - [OpenFX-G'MIC](https://github.com/NatronGitHub/openfx-gmic) (+)
  - [OpenFX-Arena](https://github.com/NatronGitHub/openfx-arena) (+)
  - [RE:Vision Effects](https://revisionfx.com/) OpenFX plugins
  - [Boris FX](https://borisfx.com/) OpenFX plugins, including Sapphire
  - [Neat Video](https://www.neatvideo.com/) denoiser
  - ...And many more! Please tell us if you successfully tested other commercial plugins.
- Intuitive user interface: Natron aims not to break habits by providing an intuitive and familiar user interface. It is possible to customize and separate the graphical user interface on any number of screens. You can re-use your layouts and share your layout files (.nl).
- Performance: In Natron, anything you do produces real-time feedback in the viewer thanks to the optimized multi-threaded rendering pipeline and support for proxy rendering (computing at a lower resolution to speed up rendering).
- Multi-task: Natron can render multiple graphs at the same time. It can also be used as a background process in headless mode.
- Recover easily from bugs: Natron's auto-save system detects inactivity and saves your work for yourself. Natron is also able to render frames in a separate process, meaning that any crash in the main application would not crash the ongoing render (and the other way around).
- Project files saved in XML and easily editable by humans.
- Fast & interactive viewer - Smooth & accurate zooming/panning even for very large image sizes (tested on 27k x 30k images).
- Real-time playback: Natron offers real-time playback with excellent performance thanks to its RAM/Disk cache. Once a frame is rendered it can be reproduced instantly afterward, even for large image sizes.
- Animate your visual effects: Natron offers a simple and efficient way to deal with keyframes with a very accurate and intuitive Curve Editor as well as a Dope Sheet to quickly edit your motion graphics.
- Command-line rendering: Natron is capable of running without a GUI for batch rendering with scripts or on a render farm.
- Rotoscoping, rotopainting, and tracking support
- Multi-view workflow: Natron saves time by keeping all the views in the same stream. You can separate the views at any time with the OneView node.
- Python scripting integration:

  - Parameters expressions
  - User-defined parameters
  - Nodes groups as Python scripts
  - Script editor to control the application overall
  - User-defined python callbacks to respond to particular checkpoints of the internals of the software (change of a parameter, before rendering a frame, etc…)
  - Integration of PySide to the GUI so that the interface is extensible with new menus and windows

- Multi-channel compositing: Natron can manipulate multi-layered EXR files thanks to OpenImageIO. Users can choose to work with any layer or channel on any node, new custom layers can also be created.

## Requirements

Natron 2.6 binaries are 64-bit only:

- Windows 10 or later, 64-bit, on an [x86-64 processor with SSE4.2](https://natron.readthedocs.io/en/rb-2.6/guide/getstarted-installation.html#checking-the-processor) (most processors since 2009–2011), and Windows 11 on Arm (ARM64, a preview; Windows 10 on Arm is untested).
- macOS 14 (Sonoma) or later, on Apple Silicon (arm64) or Intel (x86-64).
- Linux on an [x86-64 processor with SSE4.2](https://natron.readthedocs.io/en/rb-2.6/guide/getstarted-installation.html#checking-the-processor) (most processors since 2009–2011) or an aarch64 processor, with glibc 2.34 or later, for example RHEL/Rocky Linux/AlmaLinux 9, Debian 12, Ubuntu 22.04 LTS, or later. The binaries are built on Rocky Linux 9, and use the system's C++ runtime, X11 and OpenGL libraries.

The viewer needs OpenGL 2.0 with the `GL_ARB_vertex_buffer_object` and `GL_ARB_pixel_buffer_object` extensions, which almost any graphics card or integrated GPU from the last fifteen years provides. GPU rendering also needs `GL_ARB_texture_float`, `GL_ARB_framebuffer_object` (or `GL_EXT_framebuffer_object`) and `GL_ARB_vertex_array_object` (or `GL_APPLE_vertex_array_object`).

If the graphics driver is not good enough, Natron can use a software OpenGL renderer (much slower). On Linux, set the environment variable `LIBGL_ALWAYS_SOFTWARE=1` before running Natron. On Windows, select the "OpenGL Software Renderer (FOR LEGACY HARDWARE ONLY)" component in the installer.

See [System requirements](https://natron.readthedocs.io/en/rb-2.6/guide/getstarted-installation.html#system-requirements) in the User Guide for details.

## Installing

### Binary distribution

Binary distributions of Natron are available for GNU/Linux (a portable `.tar.xz` archive), Windows (an installer, `Setup.exe`, and a portable `.zip` archive that runs where it is unzipped: two separate downloads), and macOS (a `.dmg`) on [GitHub](https://github.com/NatronGitHub/Natron/releases), or from [the Natron web site](https://natrongithub.github.io/#download). These distributions contain Natron and four included sets of OpenFX plugins:

- [openfx-io](https://github.com/NatronGitHub/openfx-io/)
- [openfx-misc](https://github.com/NatronGitHub/openfx-misc)
- [openfx-arena](https://github.com/NatronGitHub/openfx-arena)
- [openfx-gmic](https://github.com/NatronGitHub/openfx-gmic)

Alternatively, on Linux systems you can install Natron through flatpak: ``` flatpak install fr.natron.Natron ```

For each architecture / operating system, you can either download a stable release, a release candidate (if available), or one of the latest snapshots. Note that snapshots contain the latest features and bug fixes, but may be unstable.

### Building and installing from source

There are instructions for building Natron and the basic plugins from source in this directory on various architectures / operating systems. Natron is built with CMake and Ninja:

- [GNU/Linux](INSTALL_LINUX.md)
- [macOS](INSTALL_MACOS.md) (the arm64 and Intel DMGs, for macOS 14 and later, are built on GitHub by `.github/workflows/macos_arm64.yml` and `macos_x86_64.yml`; on an Apple Silicon Mac, [tools/tart](tools/tart/README.md) also builds the arm64 DMG automatically in a VM)
- [FreeBSD](INSTALL_FREEBSD.md)
- [Windows](INSTALL_WINDOWS.md)

This documentation may be slightly outdated, so do not hesitate to submit updated build instructions, especially for the various GNU/Linux distributions.

### Automatic build scripts & other development tools

These can be found in [tools/README.md](tools/README.MD)

These scripts run on virtual machines running a specific operating system, setting these up is more complicated than the basic build process linked above.

## Contributing

### Low hanging fruits

You should start contributing to the Natron project by first picking an easy task, and then gradually taking more difficult tasks. Here are a few sample tasks, by order of difficulty (from 0 to 10):

- 2: Pyplugs, Shadertoy scripts (there are still developers for these, see https://github.com/NatronGitHub/natron-plugins )
- 4: Write an OpenFX plugin, starting from an example in [openfx-misc](https://github.com/NatronGitHub/openfx-misc) or from the [official OpenFX](https://github.com/NatronGitHub/openfx) examples, for example try to make an OpenFX plugin from a widely-used PyPlug. There are a few OFX plugin developers in the community.
- 5: Build Natron locally (on any system)
- 7: Compile a redistributable Natron binary (Linux is easier since we build and ship most dependencies using the build scripts)
- 9: Fix a simple Natron bug
- 10: Add new functionality to Natron (see issues)

### Logistics

We coordinate development through the [GitHub issue tracker](https://github.com/NatronGitHub/Natron/issues).

The stable version is on branch RB-2.6, where bug fixes and new features go. RB-2.7 is the Qt 6 branch. The ["master"](https://github.com/NatronGitHub/Natron/tree/master) branch holds older development work and is not used for current work. See [Contributing in the Maintainer Guide](Documentation/source/maintainers/contributing.rst) for which branch a change goes to.

Additionally, each stable release supported has a branch on its own. For example, the stable release of the v1.0. and all its bug fixes should go into that branch. At some point, a version that is no longer supported will get removed from GitHub's branches and only a release tag will be available to get the source code at that point.

Feel free to report bugs, discuss tasks, or pick up work there. If you want to make changes, please fork, edit, and [send us a pull request](https://github.com/NatronGitHub/Natron/pull/new/RB-2.6), preferably on the ["RB-2.6"](https://github.com/NatronGitHub/Natron/tree/RB-2.6) branch.

There's a `.git-hooks` directory in the root. This contains a `pre-commit` hook that verifies code styling, and that the `SIGNAL()`/`SLOT()` strings are normalized (`tools/normalize`), before accepting changes. You can add this to your local repository's `.git/hooks/` directory by doing the following:

```shell
cd Natron
mkdir .git/hooks
ln -s ../../.git-hooks/pre-commit .git/hooks/pre-commit
```

Pull requests that don't match the project code style are still likely to be accepted after manually formatting and amending your changeset. The formatting tool (`astyle`) is completely automated; please try to use it: `.git-hooks/pre-commit --fix path/to/File.cpp` formats a file the way the hook checks it.
