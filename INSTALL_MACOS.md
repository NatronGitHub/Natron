Instructions for installing Natron from sources on macOS
=======================================================

These are step-by-step instructions to compile Natron on macOS. This file is the reference for macOS installs. There are two ways to build:

- **In a VM, fully automated:** `tools/tart/README.md` builds the same MacPorts SDK in a clean macOS 14 (Sonoma) [tart](https://tart.run) VM, starting from the stock `ghcr.io/cirruslabs/macos-sonoma-base` image (see [0. A clean macOS 14 VM](#0-a-clean-macos-14-vm-tart)), builds the `.dmg` in a throw-away clone, and runs the regression tests on the `.dmg` in a bare clone of the base image. Its provisioning script (`tools/tart/provision.sh`) runs the MacPorts steps below. tart only runs on **Apple Silicon Macs** and only produces arm64 builds. Both release DMGs, arm64 and x86_64, are built on GitHub's macOS 15 runners (`macos-15`, `macos-15-intel`) by `.github/workflows/macos_arm64.yml` and `macos_x86_64.yml`, for macOS 14.0, with the same provisioning script (see "The DMGs on GitHub" in `tools/tart/README.md`); tart is not part of the release path: it validated the GitHub-built arm64 DMG once on a clean macOS 14, and stays a maintainer tool; for other Intel or universal builds, or for macOS 11 and older, use the MacPorts steps below on an Intel Mac (see "Notes for older systems"). On any Mac, the MacPorts steps below can also be run natively.
- **On your Mac:** follow the [MacPorts section](#macports-from-scratch) below.

The official macOS binaries are built with [MacPorts](https://www.macports.org) plus the custom ports in `tools/MacPorts`, using the `tools/jenkins/launchBuildMain.sh` script. That script does everything: checks out the sources, compiles the plugins and Natron, builds the `.dmg`, runs the tests and archives the result. The [MacPorts section](#macports-from-scratch) below describes how to prepare a Mac for it from scratch. On Apple Silicon it produces native arm64 binaries.

Homebrew is not supported: build with MacPorts only, and keep Homebrew out of the `PATH` (see `port_switch` below). A Homebrew tool or library found by a build silently replaces a missing MacPorts one.

Natron is built with **CMake** (see [Building with CMake](#building-with-cmake)). The release scripts (`launchBuildMain.sh`, and `tools/tart/provision.sh`, which drives it) build Natron with CMake too.

The workflow around the release build is documented in the Maintainer Guide (`Documentation/source/maintainers/build-macos.rst`). That covers keeping MacPorts up to date, the overlay maintenance, signing, and the test suite.

## Before you start

**macOS 14 (Sonoma) is the distribution baseline** of Natron 2.6 (maintainer decision, 2026-11-21): the release runs on macOS 14.0 and later: every Mach-O file targets 14.0 and loads only system libraries that macOS 14 has (`tools/tart/check-minos.sh`, `check-system-libs.sh`); the GitHub-built DMG was tested once on a clean macOS 14. These steps build on macOS 14 itself, with only the Xcode Command Line Tools and their macOS 14 SDK (no Xcode), as the tart SDK image does. Since 2026-11-28, the release DMGs and GitHub's CI use `macos-15` runners, because GitHub has no macOS 14 runners: a build runner is at most one macOS release above the deployment target, with an Xcode (16.4, macOS 15.5 SDK) that still supports it, and moves when the target moves, with a MacPorts and OSMesa SDK built for macOS 14.0; tart is not part of the release path (it validated the GitHub-built arm64 DMG once on a clean macOS 14). The steps below also work on a newer macOS, with the extra settings of section 2.

A from-scratch MacPorts install builds LLVM, Mesa (OSMesa), Qt 5's patched `qtbase` and a few ports with Natron variants from source, and installs the other ports from MacPorts' binary archives: plan for several hours and about 60 GB of free disk space. Run the long steps inside `caffeinate -i`.

## Checkout sources

The MacPorts overlay is part of the source tree, so check out the sources first:

```Shell
git clone https://github.com/NatronGitHub/Natron.git
cd Natron
git submodule update --init --recursive
```

`--recursive` matters: `libs/SequenceParsing` has its own submodule (`tinydir`), which the build needs.

In the rest of this document, `$NATRON_SRC` is the absolute path to this checkout. Set it in every shell you build from:

```Shell
export NATRON_SRC=$PWD   # in the Natron directory
export CLANG=17          # the MacPorts clang of step 5: 17 on macOS 14, the baseline (see the table there)
```

## Install Dependencies

Natron is built with MacPorts (as the official builds). Homebrew is not supported.

### The prebuilt SDK

The SDK of the release DMGs (`/opt/local` with Natron's ports, OSMesa and LLVM, for macOS 14.0) is published, for each architecture, on the [macos-sdk release](https://github.com/NatronGitHub/Natron/releases/tag/macos-sdk) (see "The SDK releases" and "The macOS SDK" in `Documentation/source/maintainers/github-builds.rst`): the SDKs that the lines of `tools/sdk-pins.txt` (one per branch, platform and architecture) and the release tags' copies of it pin (the SDK of a release is kept for its bug-fix builds), those of the last 30 days, and always the two newest of each architecture. A full SDK is two downloads:

1. OSMesa and LLVM: `osmesa-install-osmesa-mesa-<Mesa>-llvm-<LLVM>-r<N>-macos14-<arch>.tar.xz` (macOS 14 and later) from the [osmesa-install releases](https://github.com/devernay/osmesa-install/releases), checked with its `SHA256SUMS`; Natron pins `osmesa-mesa-25.0.7-llvm-19.1.7-r3`. Link it with its `link-flags.txt`, which includes `-lz` (the macOS SDK's zlib, for Mesa's shader cache, compiled in but off). The Natron SDK archive below has its own OSMesa and LLVM (`/opt/osmesa`, `/opt/llvm`, the same versions, built by section 4), so this download isn't needed with it.
2. The Natron SDK: the one that your checkout's `tools/sdk-pins.txt` pins for its branch (`RB-2.6` on RB-2.6 and on the branches made from it), `<id>.tar.zst`, `<id>` being `natron-sdk-macos-<arch>-<key>-<YYYYMMDD>-<run>` (the builds use it; the Qt 6 SDK of RB-2.7's builds, with Qt 6.12, PySide6 and Python 3.13, is `natron-sdk-macos-qt6-<arch>-...`, pinned by the `RB-2.7 macos-qt6-<arch>` line). It replaces `/opt/local` (and `/opt/osmesa`, `/opt/llvm`, `/opt/MacPorts-Natron`): use it on a Mac without MacPorts, after section 1 (the Command Line Tools) and the MacPorts `.pkg` of section 2 (for its `macports` user). It keeps the MacPorts registry, so `port installed` and `port select` work on it, but not the port archives, which `port` needs to upgrade or uninstall a port: to keep it up to date with `port` (section 11), take `<id>-full.tar.zst` instead, which has them. It is built on macOS 15 (GitHub's runners) for macOS 14.0: it builds Natron on macOS 14 and later, but keeping it up to date with `port` is for macOS 15. On another macOS, MacPorts sees every port as built for another platform, and `port upgrade outdated` rebuilds them all (as after a macOS upgrade).

The commands below use `gh`, which needs a token (`gh auth login`). Without one, download `https://github.com/NatronGitHub/Natron/releases/download/macos-sdk/<asset>` for each part, join them with `cat`, and check the result against its `.sha256` with `shasum -a 256 -c`.

```Shell
tool=.github/workflows/sdk_release.sh   # in a Natron checkout; needs gh and zstd (MacPorts' or any)
read -r id sum <<< "$(awk -v p="macos-$(uname -m)" '$1 == "RB-2.6" && $2 == p {print $3, $4}' tools/sdk-pins.txt)"
"$tool" -R NatronGitHub/Natron download -s "$sum" macos-sdk "$id.tar.zst" sdk   # joins the parts, checks the pin's SHA-256
zstd -dc "sdk/$id.tar.zst" | sudo tar -xpf - -C / opt   # only opt/: the archive also has the CI's provision logs
```

Then continue at section 10. Otherwise, build it:

### MacPorts from scratch

Run every step below from a terminal. Some `port install` steps take a long time (clang and Qt are built from source when no binary archive is available), so running them inside `caffeinate -i` is a good idea.

If Homebrew is also installed, keep it out of your `PATH` while building with MacPorts. Otherwise build scripts may silently pick up Homebrew tools and hide missing MacPorts dependencies. These shell functions (bash or zsh: put them in `~/.zshrc`, or `~/.bash_profile` for bash) switch between the two:

```Shell
path_remove() {  # remove one exact entry from PATH
  PATH=":$PATH:"; PATH=${PATH//":$1:"/":"}; PATH=${PATH#:}; PATH=${PATH%:}
}
port_switch() {  # use MacPorts, hide Homebrew
  local p
  for p in /opt/homebrew /usr/local; do
    if [ -x "$p/bin/brew" ]; then
      path_remove "$p/bin"; path_remove "$p/sbin"; path_remove "$p/opt/python/libexec/bin"
    fi
  done
  unset HOMEBREW_PREFIX HOMEBREW_CELLAR HOMEBREW_REPOSITORY
  path_remove /opt/local/bin; path_remove /opt/local/sbin
  if [ -x /opt/local/bin/port ]; then PATH="/opt/local/bin:/opt/local/sbin:$PATH"; fi
}
brew_switch() {  # use Homebrew, hide MacPorts
  path_remove /opt/local/bin; path_remove /opt/local/sbin
  if [ -x /opt/homebrew/bin/brew ]; then eval "$(/opt/homebrew/bin/brew shellenv)"
  elif [ -x /usr/local/bin/brew ]; then eval "$(/usr/local/bin/brew shellenv)"; fi
}
```

Run `port_switch` in the terminal you build from (before `launchBuildMain.sh` or `cmake`).

#### 0. A clean macOS 14 VM (tart)

The release SDK is installed in a [tart](https://tart.run) VM made from the stock cirruslabs Sonoma image; `tools/tart/natron-sdk.sh create` does all of this section and the next ones (see `tools/tart/README.md`). To do it by hand, on an **Apple Silicon** host (tart only runs there, and only arm64 guests):

```Shell
# the image used for the release SDK (NATRON_MACOS_BASE_IMAGE in tools/jenkins/macos-release.sh),
# pinned by digest; ghcr.io/cirruslabs/macos-sonoma-base:latest is the newest one
IMAGE=ghcr.io/cirruslabs/macos-sonoma-base@sha256:e2ebdfc4d354b336fe00d729c11a8136a019b8046f41cc183a2fe51b85d18f49
tart pull $IMAGE                                               # about 30 GB to download
tart clone $IMAGE natron-sdk-sonoma
tart set natron-sdk-sonoma --cpu 6 --memory 16384 --disk-size 250   # GB; the disk is sparse
tart run --no-graphics natron-sdk-sonoma &
ssh admin@$(tart ip natron-sdk-sonoma)                          # password: admin
```

The image (macOS 14.8.7 in 2026-11) has a single account, `admin` with password `admin` and passwordless `sudo`, which logs in automatically. On its first boot macOS grows the APFS container to the new disk size (`sudo diskutil apfs resizeContainer disk0s2 0` does it otherwise). (The scripts use `NATRON_MACOS_BASE_IMAGE` from `tools/jenkins/macos-release.sh`, pinned by digest for reproducible release images; `BASE_IMAGE=ghcr.io/cirruslabs/macos-sonoma-base:latest` overrides it, to try a newer image before moving the pin.)

If the guest gets no IPv4 address, or no internet access (seen behind corporate network filters, see "Networking" in `tools/tart/README.md`), reach it at its IPv6 link-local address, and give it internet access through a SOCKS proxy carried by the SSH connection, as the scripts do:

```Shell
# on the host: the guest's link-local address, on the vmnet bridge (bridge100, the one with 192.168.64.1)
A=$(tart exec natron-sdk-sonoma /sbin/ifconfig en0 | awk '/inet6 fe80/{sub(/%.*/,"",$2); print $2; exit}')
# a SOCKS proxy on the guest's 127.0.0.1:1080 only, to ports 80 and 443 only (OpenSSH 8.7 or later)
ssh -R 127.0.0.1:1080 -o PermitRemoteOpen='*:80 *:443' admin@$A%bridge100
# in the guest (curl, git and MacPorts honour it; with sudo, pass it: sudo env ALL_PROXY=... port ...)
export ALL_PROXY=socks5h://127.0.0.1:1080
```

**Order of the steps in the VM.** This section and the next one replace the Command Line Tools, so `git` doesn't work in between: in the VM, check out the sources (see "Checkout sources") after section 1, or copy them from the host (`natron-sdk.sh` copies the files that git tracks under `tools/` with rsync).

The commands of this section and of section 1 remove Homebrew and the Command Line Tools and change system settings: **run them only inside the VM**, never on your own Mac. `tools/tart/provision.sh`, which runs them for `natron-sdk.sh`, refuses to run outside a tart VM.

The image comes with things a Natron SDK must not use:

- **Homebrew** in `/opt/homebrew` (cmake, pkgconf, python@3.14, gcc, node, …), added to the `PATH` by `/etc/paths.d/homebrew` and by `eval "$(/opt/homebrew/bin/brew shellenv)"` in `~/.zprofile` (`~/.profile` is a link to it). Remove it. The tart guest agent (needed by `tart exec`) was installed with Homebrew, so move it out first:

  ```Shell
  sudo mkdir -p /usr/local/libexec
  sudo cp "$(readlink -f /opt/homebrew/bin/tart-guest-agent)" /usr/local/libexec/tart-guest-agent
  sudo perl -pi -e 's|/opt/homebrew/bin/tart-guest-agent|/usr/local/libexec/tart-guest-agent|; s|:/opt/homebrew/bin||' \
      /Library/LaunchAgents/org.cirruslabs.tart-guest-agent.plist /Library/LaunchDaemons/org.cirruslabs.tart-guest-daemon.plist
  sudo rm -rf /opt/homebrew /etc/paths.d/homebrew ~/.homebrew
  grep -v -E 'brew|HOMEBREW|rbenv|node@|PNPM' ~/.zprofile > ~/.zprofile.new && mv ~/.zprofile.new ~/.zprofile
  git config --global --remove-section filter.lfs   # git-lfs came from Homebrew
  ```

- **Command Line Tools 16.2**, with the macOS 15.2 SDK as the default SDK and Apple clang 16. They are replaced by the Command Line Tools 15.3 in the next section.

#### 1. Command Line Tools with the macOS 14 SDK

Natron needs only the **Command Line Tools for Xcode 15.3**: their default SDK is macOS 14.4's (`MacOSX.sdk` → `MacOSX14.4.sdk`; there is also a `MacOSX13.3.sdk`), and their compiler is Apple clang 15.0.0 (`clang-1500.3.9.4`), which builds Natron's C++17 (Qt 5) and C++20 (Qt 6) code for macOS 14.0. Xcode is not needed. Newer Command Line Tools (16.x) default to a macOS 15 SDK: don't use them for the release.

`softwareupdate` installs the Command Line Tools without an Apple ID when a marker file exists. First remove the installed ones if they are another version (`pkgutil --pkg-info=com.apple.pkg.CLTools_Executables` shows it):

```Shell
sudo rm -rf /Library/Developer/CommandLineTools
for p in $(pkgutil --pkgs | grep '^com\.apple\.pkg\.CLTools_'); do sudo pkgutil --forget $p; done
sudo touch /tmp/.com.apple.dt.CommandLineTools.installondemand.in-progress
softwareupdate --list                     # lists "Command Line Tools for Xcode-15.3" (and 16.2) on macOS 14
sudo softwareupdate --install "Command Line Tools for Xcode-15.3" --verbose   # about 700 MB
sudo rm /tmp/.com.apple.dt.CommandLineTools.installondemand.in-progress
sudo xcode-select -s /Library/Developer/CommandLineTools
xcrun --show-sdk-version                  # 14.4
clang --version                           # Apple clang version 15.0.0 (clang-1500.3.9.4)
```

`softwareupdate` doesn't use `ALL_PROXY`: in a VM whose internet access goes through the SSH SOCKS proxy, set the system proxy before `softwareupdate --list`, on every network service, and turn it off afterwards:

```Shell
services() { networksetup -listallnetworkservices | tail -n +2 | grep -v '^\*'; }
services | while read -r s; do sudo networksetup -setsocksfirewallproxy "$s" 127.0.0.1 1080; done
# ... softwareupdate --list and --install, as above ...
services | while read -r s; do sudo networksetup -setsocksfirewallproxystate "$s" off; done
```

The `clt` step of `tools/tart/provision.sh` does this inside the VM, and checks that the default SDK is macOS 14's and that small C++17 and C++20 programs (concepts, ranges, `std::span`, `<=>`) build for macOS 14.0; it also reports whether `std::format` is usable. (On a Mac of your own running macOS 14, `xcode-select --install` installs the newest Command Line Tools offered, 16.x, which is fine for development builds.)

If Apple stops offering the Command Line Tools 15.3 through `softwareupdate`, download "Command Line Tools for Xcode 15.3" from <https://developer.apple.com/download/all/> (this needs an Apple ID), copy the `.dmg` into the VM, and install it: `hdiutil attach Command_Line_Tools_for_Xcode_15.3.dmg`, then `sudo installer -pkg "/Volumes/Command Line Developer Tools/Command Line Tools.pkg" -target /`. The version is set by `NATRON_MACOS_CLT_VERSION` in `tools/jenkins/macos-release.sh`.

The release scripts build Natron and the plug-ins with this Apple clang (`tools/jenkins/compiler-common.sh`), as long as it supports the C++ standard of the build (C++17 with Qt5, C++20 with Qt6) and links with MacPorts' `libomp` (section 5): the plug-ins (`OFX_LIBOMP_ROOT`, passed by `build-plugins.sh`) find it (Natron itself uses no OpenMP), as in "Developing with the MacPorts SDK". Apple clang's driver has no `-fopenmp` (only `-Xpreprocessor -fopenmp`) and Xcode ships no OpenMP runtime: `NATRON_MACOS_CLANG=macports` uses a MacPorts clang instead (section 5). Apple clang also builds the ports whose Portfile selects it.

On a Mac (not needed in the VM), under *System Settings › Privacy & Security › Developer Tools* (*System Preferences › Security & Privacy › Privacy › Developer Tools* before macOS 13), enable your terminal application. This avoids Gatekeeper scans on every freshly built binary.

#### 2. MacPorts

Download and install the `.pkg` for your macOS version from <https://www.macports.org/install.php> (or <https://github.com/macports/macports-base/releases/latest>). Then update it:

```Shell
sudo port selfupdate
```

**In a VM without direct internet access:** the `.pkg`'s postinstall runs `port selfupdate`, whose rsync can't use the SOCKS proxy and hangs until it times out (several minutes); stop it from another ssh session with `sudo pkill -f rsync://rsync.macports.org`, or wait. Then fetch the ports tree over HTTPS, through the proxy, instead of `selfupdate`:

```Shell
sudo perl -pi -e 's|^rsync://\S+(\s+\[default\])|https://distfiles.macports.org/ports.tar.gz$1|' /opt/local/etc/macports/sources.conf
sudo env ALL_PROXY=socks5h://127.0.0.1:1080 port -v sync
```

**Natron 2.6 for macOS runs on macOS 14 (Sonoma) or later**, so the release build, and the MacPorts libraries bundled in the `.dmg`, are built for macOS 14 (minimum version `minos` 14.0). On macOS 14 itself, that is MacPorts' default, and its binary archives (built for the macOS they were made on) can be used. Make it explicit in `/opt/local/etc/macports/macports.conf` **before installing any port**:

```
macosx_deployment_target	14.0
```

MacPorts falls back to building a port from source, silently, when the download of its binary archive fails, which can turn seconds into hours (`llvm-18`). On a slow or flaky connection, fetch the archives first, then remove the work directories that `archivefetch` leaves (they have the dependencies' default variants, and `install` propagates the requested variants to the dependencies: without the `clean`, `install glib2 -x11` refuses to go on with a `glib2-bootstrap +x11` work directory), then install:

```Shell
sudo port archivefetch <port> <variants> rdepof:<port>
sudo port clean --work <port> <variants> rdepof:<port>   # the fetched archives are kept
sudo port install <port> <variants>
```

`tools/tart/provision.sh` does this, with retries, before every `install` and `upgrade` (except the source builds, `-s`). In a VM without direct internet access, the `.pkg`'s own `port selfupdate` (rsync) hangs until it times out, and the ports tree must be fetched over HTTPS through the proxy (see "Networking" in `tools/tart/README.md`).

On a **newer** macOS, MacPorts' binary archives of that macOS need it (e.g. minos 15.0 on Sequoia). A release SDK takes MacPorts' archives of macOS 14 instead, which are built for 14.0: give `port` the options `os.major=23 os.version=23.6.0` after each port name of every `install`, `upgrade` and `archivefetch` (e.g. `sudo port install tiff os.major=23 os.version=23.6.0 rdepof:tiff os.major=23 os.version=23.6.0`), which `tools/tart/provision.sh` does on GitHub's macOS 15 runners (`BUNDLE_ONLY_REBUILD=1`). On macOS 14 itself, and with these options, poppler also needs `legacysupport.newest_darwin_requires_legacy=0 legacysupport.use_mp_libcxx=no legacysupport.use_mp_libcxx_headers=no` after its name: its Portfile otherwise turns on MacPorts' legacy support up to darwin 23, and poppler then links `libMacportsLegacySupport`, whose Apple files are under the APSL 2.0, which can't go into the GPL DMG (its licence check fails on it), and MacPorts' libc++. The options build it with the Xcode's own libc++ headers for macOS 14.0 (install section 7). The ports registered then have the platform `darwin 23`, and `port outdated` lists them all with `(platform darwin 23 != darwin 24)` on macOS 15: compare the versions only. Every `port` command that installs needs the options, also later by hand, else it installs an archive of the newer macOS. The ports without a macOS 14 archive (the overlay ports, other variants than the default ones) are built from source, with `macosx_deployment_target 14.0`. Without the options, set `buildfromsource	always`: every port is then built from source, which takes many hours. Leave `macosx_sdk_version` unset: MacPorts then uses the SDK of the running macOS (the Command Line Tools' macOS 14.4 SDK on macOS 14). For a development build that you only run on your own Mac, you can skip this. If ports were installed before these lines were added, rebuild the ones built for a newer macOS (see "Building for an older macOS" below).

#### 3. Natron's custom ports

Natron needs modified ports. Examples: the `+natron` variants of ImageMagick7 and openimageio and the `+natronmini` variant of ffmpeg; libraw 0.22.3 with the GPL demosaic packs restored by a patch, and with the three colours taken at the middle of each 2x2 block of its half-size image, for Bayer and X-Trans sensors (no extra colour fringes at edges); x265 with the 10- and 12-bit libraries and the alpha layer (`ENABLE_ALPHA`, for HEVC with alpha); the subports `ffmpeg-lgpl`, `libraw-lgpl` and `libheif-lgpl` for COMMERCIAL builds; freetype 2.15.0 with an upstream fix for rotated text backported, and without HVF when building for macOS 14; qt5-qtbase and qt5-qttools with KDE's [Qt5 Patch Collection](https://community.kde.org/Qt5PatchCollection) (fixes backported from Qt 6, downloaded at build time), and qt5-qtbase also with a patch for a QMutex lost wake-up that hangs render threads on Apple Silicon; ffmpeg and ffmpeg-lgpl with patches for black 1-pixel columns in 10-bit DNxHD/DNxHR decoded on Apple Silicon and for a DNxHR encoder abort on high-entropy images. If you already have a MacPorts SDK with qt5, run `sudo port -v upgrade qt5-qtbase qt5-qttools` after `./sync.sh` below: the patched revisions (5.15.19_2 and 5.15.19_1) have no binary archive, so they build from source. Run `sudo port -v upgrade libraw` (and `libraw-lgpl`, if installed) to get the half-size patch (0.22.3_2). Likewise, run `sudo port -v upgrade ffmpeg` (and `ffmpeg-lgpl`, if installed) to get the patched FFmpeg (9.1_1). Run `sudo port -v upgrade x265` to get the 10- and 12-bit HEVC encoder with alpha (4.2_102; `x265 --version` shows `8bit+10bit+12bit`, and `x265 --help` lists `--alpha`); FFmpeg needs no rebuild. Run `sudo port -v upgrade openimageio` to get OpenImageIO 3.2.3.0 (MacPorts has 3.1.17.0) with patches that can read the resolutions of JPEG 2000 files, the reduced scales of JPEG files and the half-size RAW image as MIP levels (only when the program asks for them, and for RAW files only those with a colour filter array, which LibRaw halves), that write JPEG 2000 images smaller than 32 pixels, HTJ2K `.jph` files, greyscale HTJ2K images and 32-bit or float images, and report HTJ2K write errors instead of aborting, that keep the MIP levels when oiiotool crops an image to its display window, that keep the program's I/O proxy when the JPEG reader reopens a file, that find WebP without its CMake config, and that read an Ultra HDR JPEG as linear (not sRGB), with the same optional formats as the Linux and Windows SDKs (GIF, WebP, HTJ2K, and Ultra HDR JPEG through the overlay's `libultrahdr`, which MacPorts doesn't have) and without TBB, then rebuild openfx-io: its plug-ins link `libOpenImageIO.3.2`, and the upgrade removes `libOpenImageIO.3.1`, so an `IO.ofx` built before no longer loads. MacPorts reads them from a copy of `tools/MacPorts` in `/opt/MacPorts-Natron`. A copy is used rather than the source tree itself, because MacPorts accesses the ports as an unprivileged user that usually can't read your home directory.

```Shell
sudo mkdir -p /opt/MacPorts-Natron
sudo chown $(id -un):staff /opt/MacPorts-Natron
cd $NATRON_SRC/tools/MacPorts
./sync.sh          # rsync to /opt/MacPorts-Natron and run portindex, which must report "Ports failed: 0"
```

Then register it **before** the default source. Add this line above the line ending in `[default]` (usually the last line: `rsync://… [default]`, or `https://… [default]`) of `/opt/local/etc/macports/sources.conf`:

```
file:///opt/MacPorts-Natron
```

for example with:

```Shell
grep -q '^file:///opt/MacPorts-Natron' /opt/local/etc/macports/sources.conf ||
    sudo perl -0pi -e 's|^(\S+\s+\[default\b[^\]]*\])|file:///opt/MacPorts-Natron\n$1|m' /opt/local/etc/macports/sources.conf
grep -q '^file:///opt/MacPorts-Natron' /opt/local/etc/macports/sources.conf || echo 'Error: add the line to sources.conf by hand'
```

Check it with `port file openimageio`, which should print a path under `/opt/MacPorts-Natron`.

MacPorts only installs a port from a binary archive if the port's own ports tree lists archive sites, and the overlay doesn't: the overlay ports are built from source. The exception is the `qt5` Portfile, whose subports other than `qt5-qtbase` and `qt5-qttools` are unchanged and come from MacPorts' archives where they exist (on macOS 14 they do). Re-run `./sync.sh` whenever the files in `tools/MacPorts` change, including after a `git pull` or a branch switch, and before installing or upgrading ports: an out-of-date `PortIndex` makes MacPorts resolve the overlay ports with stale versions.

`./check.sh` (in the same directory; `--all` to check every overlay port, not only the installed ones) often reports obsolete Portfiles right after a `port selfupdate`: you can still use the committed overlay. It also warns when `/opt/MacPorts-Natron` differs from your checkout, meaning `./sync.sh` must be re-run. Reintegrating it with upstream is a maintainer task, see "Reintegrating upstream Portfiles into the overlay" in `Documentation/source/maintainers/build-macos.rst`.

#### 4. OSMesa and LLVM

Natron and the openfx-misc plugins use a mangled OSMesa (software OpenGL, used for headless rendering) installed in `/opt/osmesa`, with a static LLVM in `/opt/llvm`. Build both with [osmesa-install](https://github.com/devernay/osmesa-install) **before** installing the other ports. Natron 2.6 uses Mesa 25.0.7, the last Mesa release with OSMesa, and LLVM 19.1.7, as on Linux and Windows: OSMesa is thread-safe, and the Shadertoy plugin gets OpenGL 4.5 compatibility contexts. The meson build needs meson, ninja and Python 3.11 with mako, PyYAML and packaging.

```Shell
sudo mkdir -p /opt/osmesa /opt/llvm
sudo chown $(id -un):staff /opt/osmesa /opt/llvm
sudo port -v -N install cmake autoconf automake libtool pkgconfig xz meson ninja python311 py311-mako py311-yaml py311-packaging

cd $NATRON_SRC/..   # anywhere outside the Natron checkout (not in tools/MacPorts)
git clone https://github.com/devernay/osmesa-install.git
mkdir osmesa-install/build && cd osmesa-install/build
env OSMESA_VERSION=25.0.7 LLVM_VERSION=19.1.7 LLVM_BUILD=1 PYTHON=/opt/local/bin/python3.11 \
    MKJOBS=8 MACOSX_DEPLOYMENT_TARGET=14.0 ../osmesa-install.sh   # LLVM 19.1.7 into /opt/llvm, then Mesa 25.0.7 into /opt/osmesa; no sudo
```

Use the commit that Natron pins (`git -C osmesa-install checkout 0d71274b26e4834226decd532fa7b3e0fef2f206`, `NATRON_OSMESA_INSTALL_COMMIT` in `tools/jenkins/macos-release.sh`); master also works, and has the LLVM and Mesa build fixes needed with recent macOS SDKs and Xcode versions (verified with Xcode 27.2). Set `OSMESA_VERSION` and `LLVM_VERSION` anyway: they are osmesa-install's defaults today, but Natron's build shouldn't depend on them (osmesa-install commits before a450c88 defaulted to Mesa 18.3.6 with LLVM 6.0.1).

**Upgrading from Mesa 18.3.6** (the default until 2026-11): delete the old installation first, so that no LLVM 6 or Mesa 18 files are left: `sudo rm -rf /opt/osmesa /opt/llvm`, then run the commands above. Python 2.7 was only needed for Mesa 18: if `port select --show python` still shows `python27`, run `sudo port select --set python python311` (install section 8), and `sudo port uninstall python27` if nothing else uses it. Keep `gsed`: the build scripts use it (section 6).

Don't use a MacPorts or Homebrew LLVM (`LLVM_SYSTEM=1`) for release builds: the Shadertoy plugin would then depend on their dylibs.

#### 5. Compiler

Natron and the plug-ins are compiled with Apple clang, and the plug-ins use MacPorts' OpenMP runtime, `libomp`:

```Shell
sudo port -v -N install libomp
sudo port setrequested libomp
```

`NATRON_MACOS_CLANG=macports` needs a MacPorts clang (with `-fopenmp`), and so do the release scripts if Apple clang can't build the C++ standard with `libomp` (`compiler-common.sh` warns then). The `tools/tart` SDK image has one, for these fallbacks. Install the version MacPorts uses by default on your OS:

| macOS | clang port |
|---|---|
| 26 and later | `clang-22` |
| 15 | `clang-18` |
| 10.7 to 14 | `clang-17` |
| 10.6 | `clang-11` |

```Shell
CLANG=17   # from the table above: 17 on macOS 14 (the baseline) and 10.7 to 13, 18 on 15, 22 on 26 and later (also export it next to NATRON_SRC)
sudo port -v -N install clang-$CLANG
sudo port setrequested clang-$CLANG
```

In those cases, `tools/jenkins/compiler-common.sh` uses the newest installed `clang-mp-*` that is not newer than the default in the table above, so older systems such as macOS 10.15 keep using clang-17.

On a new macOS or clang version, check that OpenMP programs, built with Apple clang and with the MacPorts clang, link against the system libc++ and MacPorts' libomp (`tools/tart/provision.sh` does the same):

```Shell
/usr/bin/clang++ -std=c++17 -DREQUIRED_CPLUSPLUS=201703L -Xpreprocessor -fopenmp -I/opt/local/include/libomp $NATRON_SRC/tools/jenkins/omp-probe.cpp -o /tmp/t -L/opt/local/lib/libomp -lomp && /tmp/t && otool -L /tmp/t
clang++-mp-$CLANG -stdlib=libc++ -std=c++17 -DREQUIRED_CPLUSPLUS=201703L -fopenmp $NATRON_SRC/tools/jenkins/omp-probe.cpp -o /tmp/t && /tmp/t && otool -L /tmp/t
# expect /usr/lib/libc++.1.dylib and /opt/local/lib/libomp/libomp.dylib
```

#### 6. Build tools

```Shell
sudo port -v -N install gsed gawk coreutils findutils gzip bash bison flex doxygen \
    texinfo meson ninja help2man unzip gtest
```

(`gtest` is Google Test, required to build the unit tests: a static library, linked into the `Tests` program only, so not part of the DMG. The scripts download with curl: wget is not needed, and its gnutls and libproxy would bring in cairo `+x11` and X11 libraries. On an SDK installed before, `sudo port uninstall --follow-dependencies wget` removes it with the ports that only it needed.)

A build host that uploads its builds with the Jenkins key `~/.ssh/id_rsa_build_master` also needs `keychain` (`sudo port -v -N install keychain`): `launchBuildMain.sh` loads the key with it, and `tools/jenkins/common.sh` stops if the key exists and `keychain` doesn't.

#### 7. Libraries

```Shell
sudo port -v -N install dbus
sudo port -v -N install glib2 -x11
# Boost: boost191 (1.91, in /opt/local/libexec/boost/1.91) alone, not the "boost" meta-port (1.76)
sudo port -v -N install libjpeg-turbo libpng tiff expat boost191
sudo port -v -N install cairo -x11
sudo port -v -N install x264 x265
sudo port -v -N install libvpx +highbitdepth
sudo port -v -N install libraw +gpl2 +gpl3

# OpenEXR 3 replaces ilmbase (ignore "not installed" errors)
sudo port -v -N uninstall ilmbase opencv4 field3d
sudo port -v -N install -f openexr

# OpenColorIO 2
sudo port -v -N install minizip-ng pystring
[ -e /opt/local/include/minizip-ng ] || sudo ln -s . /opt/local/include/minizip-ng
sudo port -v -N install opencolorio  -quartz -python27 -python38 -python39 -python310 -python311 -python312 -python313 -python314

# openfx-io (SeExpr 2.11 only, for SEEXPR_HOME)
sudo port -v -N install seexpr211

# openfx-arena (pango without X11, like cairo: its default +x11 can't be rebuilt from source
# against cairo -x11, and would bundle libX11, libXft... in the DMG)
sudo port -v -N install pango -x11   # or, if pango +x11 is installed already:
# sudo port -v -N -n upgrade --enforce-variants pango -x11
# vala (to build librsvg) without its default +valadoc, which pulls in graphviz, gd2 and X11
# libraries; an older install: install it as below, then
# sudo port uninstall --follow-dependencies graphviz if "port dependents graphviz" lists nothing
sudo port -v -N install vala -valadoc
sudo port -v -N install librsvg -quartz
# poppler -boost: Boost 1.88 is not needed for its Splash backend. On macOS 14, and with the
# macOS 14 options of install section 2, its Portfile turns on MacPorts' legacy support, and
# poppler then links libMacportsLegacySupport (APSL 2.0: the DMG's licence check fails on it) and
# MacPorts' libc++: the legacysupport options turn it off (give them to every later upgrade of
# poppler too; on a newer macOS without the options of install section 2, they change nothing)
sudo port -v -N install poppler -boost legacysupport.newest_darwin_requires_legacy=0 \
    legacysupport.use_mp_libcxx=no legacysupport.use_mp_libcxx_headers=no
sudo port -v -N install librevenge libcdr-0.1 sox libzip
# with the macOS 14 options of install section 2, poppler's own come after them:
# sudo port -v -N install poppler -boost os.major=23 os.version=23.6.0 \
#     legacysupport.newest_darwin_requires_legacy=0 legacysupport.use_mp_libcxx=no \
#     legacysupport.use_mp_libcxx_headers=no
# a poppler that links them (otool -L /opt/local/lib/libpoppler.dylib): rebuild it with
# sudo port -v -N -n -s upgrade --force poppler and the legacysupport options above, then
# sudo port uninstall macports-libcxx legacy-support if "port dependents" lists nothing for them
# an older install: sudo port -v -N -n upgrade --enforce-variants poppler -boost, then
# sudo port uninstall boost boost176 boost188 if "port dependents" lists nothing else for them
sudo sed -i '' -e 's/Zstd::Zstd/zstd/' /opt/local/lib/pkgconfig/libzip.pc
# ImageMagick 7, which openfx-arena uses since Natron 2.6 (static, in /opt/local/lib/ImageMagick7).
# Natron no longer uses ImageMagick 6: if the port is installed and nothing depends on it
# (port dependents ImageMagick), remove every installed version (port installed ImageMagick):
#   sudo port uninstall ImageMagick @<version>    # for each version listed
# Its +natron variant (OpenMP) can't use Apple clang: build it with the MacPorts clang of section 5
# ($CLANG), rather than an older one that MacPorts would install for it
sudo port -v -N install ImageMagick7 +natron -x11 -openexr configure.compiler=macports-clang-$CLANG

# openfx-gmic needs no extra port: its build downloads pocketfft, its FFT library

# openfx-io
sudo port -v -N install ffmpeg +gpl2 +highbitdepth +natronmini
# COMMERCIAL builds (NATRON_LICENSE=COMMERCIAL) only: LGPL FFmpeg, LibRaw and libheif (no x264/x265),
# installed in /opt/local/libexec next to the GPL ones (see "COMMERCIAL builds" in section 10)
sudo port -v -N install ffmpeg-lgpl libraw-lgpl libheif-lgpl
# openimageio without Python bindings: Natron and the plug-ins use its library and oiiotool, never
# its Python module, which pulled NumPy in
sudo port -v -N install openimageio +freetype +natron +opencolorio +openjpeg -python310 -python311 -python312 -python313 -python314
# The SDK installs neither NumPy, onetbb, openvdb nor the GCC runtime (gcc15, gcc15-libcxx, libgcc,
# libgcc15). On an SDK installed before, rebuild openimageio without its python variant (-n: only
# openimageio), remove qt5-qtwebengine (section 8), then remove those ports if nothing links their
# libraries: run otool -L on the files (port contents) of each port that port dependents lists.
# The registry keeps the dependencies a port was built with, e.g. openimageio on onetbb or
# py311-pyside2 on NumPy (shiboken2 uses NumPy only if it is installed), so port dependents may
# list a port that no longer uses it; -f uninstalls anyway:
#   sudo port -n -v -N upgrade --enforce-variants openimageio +freetype +natron +opencolorio +openjpeg -python310 -python311 -python312 -python313 -python314
#   sudo port -f uninstall py311-numpy py311-oldest-supported-numpy   # every version that port installed lists
#   sudo port -f uninstall onetbb openvdb gcc15 gcc15-libcxx libgcc libgcc15   # those installed and unused
# and, with ImageMagick7 rebuilt with clang-$CLANG above, clang-17 if $CLANG is not 17 and nothing links it:
#   sudo port -f uninstall clang-17 llvm-17 clang_select-17 llvm_select-17
```

#### 8. Python 3.11, Qt 5 and PySide2

Python 3.10 is end-of-life and is no longer used (Python version policy, 2026-11-17): Qt 5 builds use Python 3.11 with Qt 5.15.19 and PySide2/Shiboken2 5.15.19 (MacPorts `python311`, `py311-pyside2`); Qt 6 builds use Python 3.13. To switch an existing install from Python 3.10, see [Switching from Python 3.10 to 3.11](#switching-from-python-310-to-311).

```Shell
sudo port -v -N install python311 py311-pip
sudo port -v -N install py311-sphinx
# The Qt 5 ports come with py311-pyside2: they have every Qt module that Natron builds with and
# that the packages ship (tools/jenkins/qt-modules.sh), and macdeployqt (qttools). The qt5
# meta-port isn't needed: its other modules (qttranslations, qtimageformats, qtquickcontrols,
# qtconnectivity, ...) are unused; an older install: sudo port uninstall --follow-dependencies qt5
# The overlay's py311-pyside2 doesn't depend on NumPy: shiboken2 builds without its NumPy array
# converters when NumPy is not installed. Nor on qt5-qtsvg and qt5-qtimageformats, which Natron
# doesn't use (PySide2 skips its QtSvg module); an older install:
# sudo port uninstall qt5-qtsvg qt5-qtimageformats
sudo port -v -N install py311-pyside2   # its shiboken2 builds against the clang/llvm it depends on
# The overlay's py311-pyside2 has no QtWebEngine bindings, so the SDK has no qt5-qtwebengine, nor
# the pulseaudio, FFTW, ffmpeg4, gtk3, mesa and X11 libraries that come with it. On an SDK
# installed before, upgrade py311-pyside2 (it builds from source; -u uninstalls the replaced
# image, which still depends on qt5-qtwebengine), then uninstall qt5-qtwebengine with the ports
# installed only for it, and FFTW, which earlier versions of this section installed by name:
#   sudo port -v -N -u upgrade py311-pyside2
#   sudo port uninstall --follow-dependencies qt5-qtwebengine
#   sudo port uninstall fftw-3-single fftw-3   # if installed and port dependents lists nothing

sudo port select --set python python311
sudo port select --set python3 python311
sudo port select --set sphinx py311-sphinx
sudo pip-3.11 install qtpy==1.11.2

# links expected by the build scripts
sudo ln -sfn shiboken2-3.11 /opt/local/bin/shiboken2
sudo ln -sfn Frameworks /opt/local/Library/lib
```

**Qt 6 (RB-2.7).** The Qt 6 SDK (`SDK_FLAVOUR=qt6` in `tools/tart/provision.sh`) has Python 3.13, MacPorts' Qt 6 (the `qt6` ports, 6.12) and the overlay's `py313-pyside6`, MacPorts' port with only the PySide6 modules that the packages ship, instead of the commands above:

```Shell
sudo port -v -N install python313 py313-pip
sudo port -v -N install py313-sphinx
sudo port -v -N install py313-pyside6   # with qt6-qtbase and qt6-qttools (and what qttools needs)
sudo port select --set python python313
sudo port select --set python3 python313
sudo port select --set sphinx py313-sphinx
sudo pip-3.13 install qtpy==2.4.3       # QtPy 1 has no PySide6
```

#### 9. Packaging tools (only needed to build the `.dmg`)

See [macOS packaging tools](#macos-packaging-tools) below.

#### 10. Build Natron and the DMG

```Shell
mkdir -p $HOME/Development/workspace
cd $NATRON_SRC/tools/jenkins
# NATRON_MACOS_MIN: the release target, NATRON_MACOS_RELEASE_MIN in tools/jenkins/macos-release.sh
env NATRON_MACOS_MIN=14.0 NOUPDATE=1 WORKSPACE=$HOME/Development/workspace NATRON_LICENSE=GPL \
    GIT_URL=https://github.com/NatronGitHub/Natron.git GIT_BRANCH=RB-2.6 \
    UNIT_TESTS=false BUILD_NAME=natron_github_RB2 BUILD_NUMBER=1 \
    COMPILE_TYPE=release MKJOBS=8 \
    ./launchBuildMain.sh
```

`launchBuildMain.sh` builds Natron with CMake (`tools/jenkins/build-natron.sh` configures it with the release options, runs `cmake --install` with `NATRON_INSTALL_LAYOUT=PORTABLE`, and stages the result for the installer script). Extra CMake options go in `NATRON_EXTRA_CMAKE_FLAGS`, e.g. `NATRON_EXTRA_CMAKE_FLAGS=-DNATRON_FAST_MATH=ON`. Natron has no crash reporter: Breakpad was removed and nothing replaces it yet. It checks out Natron (`GIT_URL`, `GIT_BRANCH`) and the plug-ins from GitHub: local changes in `$NATRON_SRC` are not built, except for the `tools/` scripts and the overlay. To build local changes, see "Developing with the MacPorts SDK".

The `.dmg` ends up in `$HOME/Development/workspace/builds_archive/natron_github_RB2/1/`, named `Natron-<branch>-<date>-<commit>-macOS<version>-<arch>.dmg`, where `<version>` is the oldest macOS it runs on. **Release or development target.** With `NATRON_MACOS_MIN=14.0`, as above (release builds; `tools/tart/provision.sh` sets it from `NATRON_MACOS_RELEASE_MIN` in `tools/jenkins/macos-release.sh`), `tools/jenkins/common.sh` builds Natron and the plug-ins for macOS 14.0, and `launchBuildMain.sh` then runs `tools/tart/check-minos.sh` on the `.dmg`, which fails the build if a Mach-O file in it needs a newer macOS (the list is in `<dmg name>-minos.txt`; `tools/tart/natron-build.sh` checks it again on the host). This only works with ports built for 14.0 (install section 2). Without `NATRON_MACOS_MIN` (development builds), Natron and the plug-ins are built for the build Mac's own macOS, so that the plug-ins can bundle MacPorts' ordinary binary archives (their deploy step, `OFX_DEPLOY_STRICT_MINOS`, rejects a library built for a newer macOS than the target), and the DMG is named after it. An explicit `MACOSX_DEPLOYMENT_TARGET` wins over both. Use `UNIT_TESTS=true` to also run the render regression suite (Natron-Tests); this adds `-tests.txt` and `-unit_tests_failures.zip` next to the DMG. `BUILD_FROM=N` / `BUILD_TO=N` run only some of the six steps (checkout, plugins, Natron, installer, tests, archive).

**Check a DMG on a bare macOS 14.** The release DMGs are built and tested on GitHub (see `tools/tart/README.md`); a check on a bare macOS 14 was done once for the GitHub-built arm64 DMG, and is worth repeating after a change of the SDK or of the deployment target, and for any DMG built by hand. A DMG that runs in the SDK VM may still depend on something that only the SDK has (a MacPorts library that wasn't bundled, the Command Line Tools, Python modules). With tart, `tools/tart/natron-test.sh Natron-….dmg` runs the full [Natron-Tests](https://github.com/NatronGitHub/Natron-Tests) suite against the DMG's `NatronRenderer` in a throw-away clone of the stock `macos-sonoma-base` image, from which it removes the Command Line Tools and Homebrew, and writes `<dmg name>-tests.txt` and `<dmg name>-unit_tests_failures.zip` next to the DMG. For a DMG built by hand, **attach both files to the GitHub release, next to the DMG**, as for v2.5.0 (e.g. `Natron-2.5.0-macOS12-x86_64-tests.txt`). Not for a DMG built on GitHub: on a pre-release tag its workflow has already attached its own test results under the same names, which a second upload would fail on or overwrite. `natron-test.sh` exits with status 1 if a test fails that isn't a known failure, or if a known failure passes: the known failures are listed in Natron-Tests (`integration/known_failures/common.txt`, `macos.txt` and `arm64.txt` or `x86_64.txt`, reported as `KNOWN FAIL`; a listed test that passes is reported as `UNEXPECTED PASS` and fails the run, and the list must then be updated). Review the failures, and add the accepted ones to those lists, with their issue, through a Natron-Tests pull request (see `tools/tart/README.md`). Without tart, copy `Natron.app` and Natron-Tests to a Mac running macOS 14 without MacPorts, and run `runTests.sh` from its `integration/` directory as shown in "Testing" in `Documentation/source/maintainers/build-macos.rst` (it needs a `gtimeout`; it sets a private, empty `NATRON_DISK_CACHE_PATH` itself unless one is given).

The plug-ins (openfx-misc, openfx-io, openfx-arena, openfx-gmic) are built with their CMake builds, with `-DOFX_DEPLOY_BUNDLES=ON` (`tools/jenkins/build-plugins.sh`): Natron builds the plug-ins with CMake only.

For a release, build a tag instead of a branch:

```Shell
# NATRON_MACOS_MIN: NATRON_MACOS_RELEASE_MIN in tools/jenkins/macos-release.sh
env NATRON_MACOS_MIN=14.0 NATRON_DEV_STATUS=STABLE RELEASE_TAG=2.6.0 NATRON_BUILD_NUMBER=1 NOUPDATE=1 WORKSPACE=$HOME/Development/workspace \
    NATRON_LICENSE=GPL GIT_URL=https://github.com/NatronGitHub/Natron.git \
    UNIT_TESTS=true BUILD_NAME=natron_github_RB2 BUILD_NUMBER=1 COMPILE_TYPE=release MKJOBS=8 \
    ./launchBuildMain.sh
```

**COMMERCIAL builds.** `NATRON_LICENSE=COMMERCIAL` builds a DMG without any GPL component. It needs the overlay's subports `ffmpeg-lgpl`, `libraw-lgpl` and `libheif-lgpl` (install section 7), which install an LGPL FFmpeg (the same as `ffmpeg +highbitdepth +natronmini`, without `+gpl2`), a LibRaw without the demosaic packs and a libheif without the x264 and x265 encoders in `/opt/local/libexec/ffmpeg-lgpl`, `/opt/local/libexec/libraw-lgpl` and `/opt/local/libexec/libheif-lgpl`. openfx-io is built against the first two (`tools/jenkins/common.sh`), and `build-plugins.sh` replaces the libheif and LibRaw that openimageio links in the plug-in bundles with theirs (same version and ABI). Both `build-plugins.sh` and `build-OSX-installer.sh` then run `tools/jenkins/check-commercial-bundle.sh`, which fails the build if a bundled library is GPL, links a GPL library (x264, x265, Xvid, poppler, SoX, FFTW, ...), is an FFmpeg library whose licence (`avcodec_license()`, `ffmpeg -L`) is not LGPL 2.1 or later, is a LibRaw with a GPL demosaic pack, or is one of the Qt modules that are GPL-3 only (Qt Charts, Data Visualization, Network Authorization, Designer, ...) or their PySide2 module. `build-OSX-installer.sh` leaves these Qt frameworks and PySide2 modules out of every DMG, GPL or COMMERCIAL, with every other Qt module that Natron doesn't use (`tools/jenkins/qt-modules.sh`). The check can also be run by hand on any app, bundle or directory: `tools/jenkins/check-commercial-bundle.sh Natron.app`. With tart: `tools/tart/natron-build.sh -l COMMERCIAL`.

Signing, notarization and the test suite are described in `Documentation/source/maintainers/build-macos.rst`.

#### 11. Keeping MacPorts up to date

Do this every few weeks, and before a release build. Each step is safe to stop after; the `sudo` steps need your password.

**MacPorts reads Natron's ports only from `/opt/MacPorts-Natron`, which is a copy of the `tools/MacPorts` directory of the checkout you last ran `./sync.sh` from.** If that was an old branch or another worktree, MacPorts silently uses its old Portfiles. So always sync from an up-to-date checkout of the branch you build (step 1), and check the copy (step 3).

1. **Update the checkout** of the branch you build (usually `RB-2.6`):

   ```Shell
   cd $NATRON_SRC && git switch RB-2.6 && git pull
   ```

2. **Use MacPorts, not Homebrew, in this terminal.** Run `port_switch` (see "MacPorts from scratch" above), or `. $NATRON_SRC/tools/MacPorts/macports-env.sh`. Then check that none of these resolve to `/opt/homebrew` or `/usr/local`:

   ```Shell
   which port pkg-config cmake ninja python3
   ```

3. **Update MacPorts and publish the overlay:**

   ```Shell
   sudo port selfupdate
   cd $NATRON_SRC/tools/MacPorts
   ./sync.sh
   diff -rq -x 'PortIndex*' $NATRON_SRC/tools/MacPorts /opt/MacPorts-Natron
   ```

   `./sync.sh` must end with `Ports failed: 0`, and the `diff` must print nothing.

4. **Check the overlay against upstream:**

   ```Shell
   ./check.sh
   ```

   It lists each overlay Portfile (or `files/` patch) whose upstream version changed, with a suggested command. If it lists anything, bring the overlay up to date first, as described in "Reintegrating upstream Portfiles into the overlay" in the Maintainer Guide (`Documentation/source/maintainers/build-macos.rst`), commit the result, and run `./sync.sh` again from that checkout. You can also skip this and keep using the committed overlay: it still works, it's just behind upstream.

   Some overlay ports are deliberately **pinned** to a version other than upstream's. Their `Portfile` is kept when reintegrating; only `Portfile.orig` follows upstream:

   | port | pinned version | reason |
   |---|---|---|
   | `graphics/libraw` | 0.22.3 + patches (upstream: 0.22.3 without them) | the GPL demosaic packs (`+gpl2 +gpl3`) are restored by a Natron patch; another one takes the three colours at the middle of each 2x2 block of the half-size image (Bayer and X-Trans); and the fixes for CVE-2026-135167, -135177, -150694, -150718 (upstream commits) and -135176 (a Natron patch), which no LibRaw release has yet |
   | `graphics/librsvg` | 2.63.5 (upstream: 2.58.5) + patch | the 2.58 series has no fix for CVE-2026-96889; built with meson and cargo-c (as upstream's `librsvg-devel`), without AVIF; unpin when upstream reaches 2.63.5 or a later release with the fix |
   | `graphics/opencolorio` | 2.6.0 (upstream: 2.5.1) | VFX Reference Platform CY2027; keep it until upstream reaches 2.6, and rev-bump `openimageio` when the OCIO minor version changes |
   | `graphics/openimageio` | 3.2.3.0 (upstream: 3.1.17.0) + patches | the latest OpenImageIO release, with patches that can read the JPEG 2000 resolutions, the JPEG reduced scales and the half-size RAW image as MIP levels (on request; for RAW, only the files with a colour filter array), that write JPEG 2000 images smaller than 32 pixels, HTJ2K `.jph` files, greyscale HTJ2K images and 32-bit or float images, and report HTJ2K write errors instead of aborting, that keep the MIP levels when oiiotool crops an image to its display window, that keep the program's I/O proxy when the JPEG reader reopens a file, that find WebP without its CMake config (MacPorts' webp is built with autotools), and that label an Ultra HDR JPEG's HDR image linear, not sRGB; GIF, WebP, HTJ2K and Ultra HDR JPEG on (the `+natron` variant fails to configure if one is missing) and TBB off, as in the Linux and Windows SDKs; unpin when upstream reaches 3.2.3.0, keeping the Natron patches |
   | `print/freetype` | 2.15.0_2 (upstream: 2.15.0_0) + patch | no HVF (`/usr/lib/libhvf.dylib`, macOS 15.4+) when `macosx_deployment_target` is older than 15.4: built with a macOS 15.4+ SDK, FreeType's `-lhvf` made `Arena.ofx` fail to load on macOS 14; and a backport of FreeType's unreleased fix 05f343a: 2.15.0 resets reflected transforms rotated within about 1.8° of 45°, 135°, 225° or 315° to the identity, so such text in openfx-arena's Text comes out unrotated; unpin when MacPorts ships a FreeType release that contains 05f343a (2.15.1 or later). Check that upstream has 05f343a before unpinning: `check.sh` only compares version and revision, so a rev-bump alone isn't enough. `sudo port -v upgrade outdated` picks up the revision bump |
   | `audio/sox` | 14.9.0.1, sox_ng (upstream: SoX 14.4.2) | sox_ng, the maintained fork of SoX (SoX 14.4.2 is unmaintained and has unpatched CVEs), installed with the SoX names (`sox.h`, `sox.pc`, `sox`) for openfx-arena's AudioCurve; its library is `libsox_ng.5.dylib`; built without the Opus reader, which is GPL 2.0 only; unpin when upstream's `sox` moves to sox_ng |

5. **See what would be upgraded,** now that the overlay is published:

   ```Shell
   port outdated
   ```

6. **Upgrade the installed ports.** On an SDK that still has qt5-qtwebengine, first upgrade py311-pyside2 and uninstall qt5-qtwebengine as install section 8 says, as `tools/tart/provision.sh` does: otherwise this upgrades qt5-qtwebengine too (on x86_64 from source, for hours) before it is removed. Then upgrade the other ports, and after the upgrades do the cleanup of install section 7 (NumPy `-gfortran`, the GCC runtime, onetbb, openvdb):

   ```Shell
   sudo port -v upgrade outdated
   ```

   This can pull in new dependencies or variants, and can take hours when a big port (Qt, LLVM) changed. If it stops on a failure, upgrade the remaining ports one by one, so that one broken port doesn't block the others:

   ```Shell
   sudo -v; for p in $(port -q echo outdated | awk '{print $1}'); do echo "== $p"; sudo port -v upgrade "$p"; done 2>&1 | tee /tmp/natron-port-upgrade.log
   ```

   MacPorts never downgrades a port. If a pinned port was installed in a newer version, remove the inactive versions first (`port uninstall` refuses to choose when several versions are installed), then uninstall it and install it again with the variants of install section 7:

   ```Shell
   sudo port uninstall inactive
   sudo port -f uninstall libraw && sudo port -v -N install libraw +gpl2 +gpl3
   ```

   If `port installed ffmpeg` shows `+vmaf`, reinstall it the same way with `+gpl2 +highbitdepth +natronmini`.

   `upgrade` keeps the installed variants. If `port installed libraw` doesn't show `+gpl2+gpl3` (an install made before the GPL builds included LibRaw's AMaZE demosaic pack), install that variant: it replaces the active one.

   ```Shell
   sudo port -v -N install libraw +gpl2 +gpl3
   ```

   If `port installed giflib` shows a 5.x version, it is the giflib that Natron's overlay used to have: upstream's giflib is the older 4.2.3, so it is never upgraded, and `giflib5` replaces it. Uninstall it if `port dependents giflib` lists nothing, or if none of the ports listed links its `libgif` (`otool -L`), with `sudo port -f uninstall giflib`.

   The overlay's `openssl` shim selects OpenSSL 4 (`openssl4`, the 4.1 series). `upgrade outdated` installs it, and rebuilds the overlay ports that take OpenSSL 4 explicitly (`python311`, `qt5-qtbase`, `curl`, `minizip-ng`, and in the qt6 SDK `python313` and `qt6-qtbase`). The other ports that link OpenSSL through the shim are **not** rebuilt by `rev-upgrade`: they link `/opt/local/libexec/openssl3/lib/libssl.3.dylib`, which stays valid while `openssl3` is installed. Find them and rebuild them:

   ```Shell
   stale=$(for p in $(port -q dependents openssl); do port -q contents "$p" | grep -E '\.(dylib|so)$|/bin/[^/]+$' | xargs otool -L 2>/dev/null | grep 'libexec/openssl3/' >/dev/null && echo "$p"; done); echo $stale
   sudo port -n -v upgrade --force $stale
   ```

   `build-OSX-installer.sh` fails if any binary of the app (Natron, its libraries, the plug-ins) still links `libssl.3.dylib` or `libcrypto.3.dylib`: openfx-arena's `Arena.ofx` links whatever `-L/opt/local/lib` finds, so rebuild the plug-ins after the ports. Uninstall `openssl3` once `port dependents openssl3` lists nothing (a build tool may keep it; the qt6 SDK's `qt6-qtbase` takes OpenSSL 4 from the overlay), and the former OpenColorIO 1 (`opencolorio1`, which the SDK no longer has) with `tinyxml`: `sudo port uninstall opencolorio1 tinyxml`.

7. **Re-apply the install fixups.** An upgrade of the ports concerned can undo them. Re-run the `ln`, `sed`, `port select` and `pip` commands of install sections 7 (the `minizip-ng` link and `sed`, the `libzip.pc` `sed`) and 8 (`port select` for `python`, `python3` and `sphinx`, `pip-3.11 install qtpy==1.11.2`, and the `shiboken2` and `/opt/local/Library/lib` links). They are safe to run again. In tart, the `fixups` step of `tools/tart/provision.sh` re-applies the links, `sed`s and `port select`s after every update (`qtpy` is installed by its `python_qt` step).

8. **Reclaim disk space:**

   ```Shell
   sudo port uninstall inactive
   sudo port clean --work --dist installed
   sudo port reclaim
   ```

   `port clean --work --dist installed` removes the build directories and the downloaded source archives of the installed ports, and keeps their logs. Don't delete `/opt/local/var/macports/software`: MacPorts needs those archives to deactivate and reactivate ports.

9. **Rebuild and test,** if the upgrade touched anything Natron or the plug-ins link to: `qt5`, `py311-pyside2`, `python311`, `boost191`, `ffmpeg`, `openimageio`, `opencolorio`, `libraw`, `openexr`, `ImageMagick7`, `poppler`, `cairo`, `freetype`, … Rebuild from a fresh build directory (install section 10, or "Developing with the MacPorts SDK" below), clear Natron's cache (`rm -rf ~/Library/Caches/INRIA/Natron`), and run the unit tests (see [Testing](#testing)). The release DMGs get the Natron-Tests regression suite in their GitHub workflows, which attach its `-tests.txt` and `-unit_tests_failures.zip` to the release; for a DMG built by hand, run it on a bare macOS 14 (`tools/tart/natron-test.sh`, see install section 10).

With the tart VMs (`tools/tart`), `tools/tart/natron-sdk.sh update` does steps 3 to 7 inside a copy of the SDK image: it installs the MacPorts version set by `MACPORTS_VERSION` in `tools/tart/provision.sh` and syncs the ports tree (instead of `selfupdate`), copies the host checkout's `tools/` into the VM (so update the host checkout first, step 1), runs `check.sh` (and only warns if the overlay is behind upstream: reintegrate on the host first), `./sync.sh`, reinstalls the pinned ports whose installed version differs from the overlay, uninstalls ImageMagick 6 (every installed version) if nothing depends on it, upgrades `py311-pyside2` and uninstalls `qt5-qtwebengine` with the ports that only it needed (pulseaudio, FFTW, ffmpeg4, gtk3, mesa, X11 libraries...) if nothing links it, and stops if it is still installed, then upgrades `poppler` (without GPGME and NSS, and without MacPorts' legacy support: `natron-sdk.sh` turns it off in the VM's copy of the overlay's poppler Portfile, and checks afterwards that poppler links neither `libMacportsLegacySupport` nor MacPorts' libc++) and uninstalls `gpgmepp` and `nss` with the ports that only they needed, and `qt5-qtsvg` and `qt5-qtimageformats`, if nothing links them, all before the upgrades; then it upgrades the outdated ports one by one, installs `ImageMagick7 +natron` if the image doesn't have it yet, and, after the Python migration (which also rebuilds `openimageio` without its python variant), uninstalls NumPy, then the GCC runtime (the installed gccNN, gccNN-libcxx and libgcc ports), onetbb and openvdb, the overlay's former giflib 5, `giflib5` (the overlay's `libjxl` uses `giflib6`), `zstdConfig.cmake` (the overlay's `minizip-ng` doesn't need it, and the qt6 ports can't be built while it is active), and clang-17 and llvm-17 where the SDK's MacPorts clang is newer, if nothing links their libraries (the check reads the linkage, not only `port dependents`, whose registry can be stale), and `wget`, the `qt5` meta-port and `graphviz` (after reinstalling `vala -valadoc`) with the ports that only they needed; it rebuilds from source the ports (and OSMesa/LLVM) built for a macOS newer than 14.0, if any (see "Building for an older macOS"; on the macOS 14 image there should be none), rebuilds OSMesa/LLVM if they are not Mesa 25.0.7 / LLVM 19.1.7 (install section 4), and re-applies the fixups. The previous image is kept as `natron-sdk-sonoma-prev`. See `tools/tart/README.md`.

#### Switching from Python 3.10 to 3.11

Until 2026-11-17 the SDK used Python 3.10, which is end-of-life. On a machine installed before, after the routine above (steps 1 to 6), install the Python 3.11 ports, rebuild `openimageio` without Python bindings, and redo the selections and links of install sections 8 and 9:

```Shell
sudo port -v -N install python311 py311-pip
sudo port -v -N install py311-sphinx
sudo port -v -N install py311-pyside2       # builds from source if there is no binary archive: allow an hour or more
sudo port -v -N install py311-dmgbuild      # only to build the .dmg
# -n: only openimageio is rebuilt (without it, --enforce-variants would apply the variants to its dependencies)
sudo port -n -v -N upgrade --enforce-variants openimageio +freetype +natron +opencolorio +openjpeg \
    -python310 -python311 -python312 -python313 -python314

sudo port select --set python python311
sudo port select --set python3 python311
sudo port select --set sphinx py311-sphinx
sudo pip-3.11 install qtpy==1.11.2

sudo ln -sfn shiboken2-3.11 /opt/local/bin/shiboken2
sudo ln -sfn dmgbuild-3.11 /opt/local/bin/dmgbuild   # if py311-dmgbuild is installed
```

Also `sudo port -v -N install py311-mako py311-yaml py311-packaging`: they are needed to rebuild OSMesa (install section 4).

Check that the build sees Python 3.11: `python3 --version`, `ls -l /opt/local/bin/shiboken2`, and `port installed openimageio` (it must show no `+python3NN` variant). `opencolorio` is installed without Python bindings and needs no change. Then rebuild Natron from a **fresh** build directory, with `-DPython3_EXECUTABLE=/opt/local/bin/python3.11` (a build directory configured with Python 3.10 keeps it in its CMake cache), and run the tests (step 9).

Once Natron builds and passes the tests, remove Python 3.10 and everything that uses it. Remove the inactive ports first: the variant switch leaves the old `openimageio +python310` installed but inactive, and it would still show up as a dependent of `python310`. Then check that `port rdependents python310` (recursive) lists only `py310-*` ports; if the active `openimageio` is listed, the variant switch above didn't happen, so don't go on:

```Shell
sudo port uninstall inactive
port rdependents python310
sudo port uninstall --follow-dependents python310
sudo port uninstall python3_select-310   # the python3 selector entry for 3.10, a dependency of python310
port echo leaves                         # review: unrequested ports nothing depends on any more
```

The `pip`, `cython` and `sphinx` selector entries for 3.10 belong to the `py310-*` ports and go away with them. Uninstall the ports listed by `port echo leaves` only if you don't need them (`sudo port uninstall leaves` removes them all, including build dependencies such as `clang-18` that a later rebuild of `py311-pyside2` would install again).

With tart, `tools/tart/natron-sdk.sh update` does all of this except the removal of Python 3.10 (`step_python_migrate` in `tools/tart/provision.sh`, then its `fixups` step).

#### After a macOS upgrade

A new major version of macOS (e.g. 15 to 26) needs a new MacPorts and a reinstall of every port: ports built for the previous macOS may not work any more, and `port selfupdate` doesn't fix that. This follows the [MacPorts migration procedure](https://trac.macports.org/wiki/Migration).

1. **Update the Command Line Tools** for the new macOS (install section 1; `softwareupdate --list` shows the versions offered), and `sudo xcode-select -s /Library/Developer/CommandLineTools`. A release build stays on macOS 14 with the Command Line Tools 15.3; on a newer macOS, set `buildfromsource always` in `macports.conf` (install section 2).

2. **Install the MacPorts `.pkg` for the new macOS** from <https://www.macports.org/install.php>. It keeps your `/opt/local/etc/macports/sources.conf`. Check that the overlay is still registered (otherwise redo install section 3):

   ```Shell
   grep -q '^file:///opt/MacPorts-Natron' /opt/local/etc/macports/sources.conf && port file openimageio
   ```

   `port file openimageio` must print a path under `/opt/MacPorts-Natron`.

3. **Use MacPorts, not Homebrew,** and update the checkout (steps 1 and 2 of "Keeping MacPorts up to date").

4. **Save the list of installed and requested ports,** after removing the inactive versions (otherwise they are reinstalled too), and keep a copy:

   ```Shell
   sudo port uninstall inactive
   port -qv installed > ~/myports.txt
   port echo requested | cut -d ' ' -f 1 | uniq > ~/requested.txt
   test -s ~/myports.txt && test -s ~/requested.txt && cp ~/myports.txt ~/requested.txt ~/Desktop/
   ```

   Don't go on unless the `test` succeeded.

5. **Uninstall all ports,** then clean up:

   ```Shell
   sudo port -fp uninstall installed
   sudo port reclaim
   ```

6. **Publish the overlay again,** so that the reinstall uses Natron's ports:

   ```Shell
   cd $NATRON_SRC/tools/MacPorts && ./sync.sh
   diff -rq -x 'PortIndex*' $NATRON_SRC/tools/MacPorts /opt/MacPorts-Natron
   ```

7. **Rebuild OSMesa** if you use it (install section 4). It must be built before the ports that need it, so do it now, before the reinstall.

8. **Reinstall the ports** with MacPorts' `restore_ports.tcl` script, which reinstalls them with the same variants. Download it outside the Natron checkout:

   ```Shell
   cd /tmp
   curl --location --remote-name https://github.com/macports/macports-contrib/raw/master/restore_ports/restore_ports.tcl
   chmod +x restore_ports.tcl
   sudo ./restore_ports.tcl ~/myports.txt
   sudo port unsetrequested installed
   xargs sudo port setrequested < ~/requested.txt
   ```

   (A file downloaded with a web browser instead of `curl` also needs `xattr -d com.apple.quarantine restore_ports.tcl`.) If a port fails, reinstall it by hand with the commands and variants of install sections 4 to 9, which are the reference for Natron's variants (`ImageMagick7 +natron`, `ffmpeg +natronmini`, `libraw +gpl2 +gpl3`, ...).

9. **Re-apply the install fixups** (step 7 of "Keeping MacPorts up to date"): `restore_ports.tcl` doesn't restore `port select` choices, `pip` packages or hand-made links.

10. **Check the compiler** (install section 5), then rebuild from a fresh build directory and test (step 9 of "Keeping MacPorts up to date"). A clean rebuild is mandatory after a macOS upgrade.

#### Building for an older macOS

The release supports macOS 14 and later (see install section 2). On macOS 14 itself, MacPorts' binary archives are built for 14.0 and nothing needs rebuilding. On a newer macOS, ports installed from MacPorts' binary archives, or before `macosx_deployment_target 14.0` and `buildfromsource always` were set in `macports.conf`, are built for the macOS they were installed on, and their dylibs make the `.dmg` require that macOS. `tools/tart/check-minos.sh` (`-t TARGET`, default 14.0) lists the Mach-O files that need a newer macOS than the target. To rebuild every port that has one, from source and in dependency order:

```Shell
CHECK=$NATRON_SRC/tools/tart/check-minos.sh
for p in $(port -q installed active | awk '{print $1}'); do
    port -q contents $p | $CHECK -t 14.0 -l > /dev/null 2>&1; [ $? = 1 ] && echo $p
done > ~/rebuild.txt
sudo port -n -s upgrade --force $(cat ~/rebuild.txt)   # one port at a time is also fine
```

`-n` rebuilds only the given ports, `-s` builds from source, and `--force` rebuilds ports that are up to date. The ports are rebuilt in the order given: putting the dependencies first is safer (a port may link a static library or inline a header of a dependency), and the tart step below does that. Rebuild OSMesa and LLVM too (install section 4, with `MACOSX_DEPLOYMENT_TARGET=14.0`): `$CHECK /opt/osmesa/lib /opt/llvm/lib/libLLVMSupport.a` tells whether they need it. A few ports may stay too new after a rebuild (prebuilt binaries, or a build system that ignores `MACOSX_DEPLOYMENT_TARGET`): that only matters if their files end up in the `.dmg`, which `check-minos.sh` on the `.dmg` tells. `tools/tart/natron-sdk.sh update` does all of this in the tart SDK image (`step_macports_conf` and `step_rebuild_target` in `tools/tart/provision.sh`); there, MacPorts' `rev-upgrade` only reports (`revupgrade_autorun no`, `revupgrade_mode report` in `macports.conf`), and `step_rebuild_target` rebuilds the ports with broken links itself, once, so that a broken dependency can't make MacPorts rebuild the same ports from source after each port of the loop.

#### Developing with the MacPorts SDK

`launchBuildMain.sh` builds everything from fresh checkouts. To work on Natron or the plugins directly, build them from your own checkouts.

The OpenFX plugins ([openfx-io](https://github.com/NatronGitHub/openfx-io), [openfx-misc](https://github.com/NatronGitHub/openfx-misc), [openfx-arena](https://github.com/NatronGitHub/openfx-arena), [openfx-gmic](https://github.com/NatronGitHub/openfx-gmic)) build the way `tools/jenkins/build-plugins.sh` builds them, with CMake (Natron builds the plug-ins with CMake only). The bundles go to `~/OFX/Natron-release`, which is the directory that `OFX_PLUGIN_PATH` points to in the commands below.

```Shell
mkdir -p ~/src && cd ~/src
for p in openfx-io openfx-misc openfx-arena openfx-gmic; do git clone --recursive https://github.com/NatronGitHub/$p.git; done
```

They use openfx's CMake helpers. Build them with Apple clang and MacPorts' `libomp` (`OFX_LIBOMP_ROOT`, as `build-plugins.sh` does; `-DCMAKE_CXX_COMPILER=clang++-mp-$CLANG -DCMAKE_CXX_FLAGS=-stdlib=libc++` works too), as C++17 with a Qt5 Natron (`-DOFX_CXX_STANDARD=20` with Qt6), and install the bundles straight into `~/OFX/Natron-release`. openfx-arena needs the ImageMagick 7 of install section 7 (`ImageMagick7 +natron`, in `/opt/local/lib/ImageMagick7`): its pkg-config files must come first, as `build-plugins.sh` does with `MAGICK7_PREFIX`, or pkg-config may find another ImageMagick in `/opt/local` instead.

```Shell
for p in openfx-misc openfx-io openfx-arena openfx-gmic; do
  cd ~/src/$p
  env PKG_CONFIG_PATH=/opt/local/lib/ImageMagick7/lib/pkgconfig \
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DOFX_LIBOMP_ROOT=/opt/local \
      -DCMAKE_PREFIX_PATH=/opt/local -DSEEXPR_HOME=/opt/local -DOFX_CXX_STANDARD=17 \
      -DPLUGIN_INSTALLDIR=$HOME/OFX/Natron-release
  cmake --build build -j$(sysctl -n hw.ncpu) && cmake --install build
done
```

CMake's `Release` uses `-O3`, and `build-plugins.sh` uses `-O3 -g` for its `RelWithDebInfo` builds, without fast math (`-Ofast` would break the plug-ins' NaN and infinity checks). `build-plugins.sh` also passes `-DOFX_DEPLOY_BUNDLES=ON`, which copies the MacPorts libraries into the bundles for the DMG; a development build doesn't need it. `SEEXPR_HOME` is only used by openfx-io, and `PKG_CONFIG_PATH` only by openfx-arena: the others ignore them (openfx-misc warns that `SEEXPR_HOME` is unused). For CPU rendering in Shadertoy, add `-DUSE_OSMESA=ON` for openfx-misc. It uses the OSMesa and LLVM of install section 4: `/opt/osmesa` and `/opt/llvm` by default, or set `-DOSMESA_PATH` and `-DLLVM_PATH`. openfx-arena builds with OpenMP, as Natron's ImageMagick 7 does. openfx-gmic downloads the G'MIC sources (`-DGMIC_DOWNLOAD_DIR` keeps them in a directory of your choice) and uses pocketfft for its FFT. The CMake options are listed in each repository's `README.md` and `CMakeLists.txt`.

Natron itself builds with CMake, the system (Apple) clang and the MacPorts libraries (see [Building with CMake](#building-with-cmake) below), from `$NATRON_SRC`, with Homebrew off the `PATH`:

```Shell
cd $NATRON_SRC
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DNATRON_BUILD_TESTS=ON \
    -DCMAKE_C_COMPILER=/usr/bin/clang -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
    -DCMAKE_PREFIX_PATH="/opt/local/libexec/qt5;/opt/local" -DBoost_ROOT=/opt/local/libexec/boost/1.91 \
    -DPython3_EXECUTABLE=/opt/local/bin/python3.11
cmake --build build -j$(sysctl -n hw.ncpu)
```

The application is then `build/App/Natron.app`. The release scripts add the options of the official builds: `-DNATRON_BUILD_CONFIG=SNAPSHOT` (or `ALPHA`, `BETA`, `RC`, `STABLE`), `-DNATRON_NO_ASSERTIONS=ON` and `-DNATRON_INSTALL_LAYOUT=PORTABLE` (see `Documentation/source/maintainers/building.rst`).

The OCIO configuration comes from the OpenColorIO-Configs download (see [Download OpenColorIO-Configs](#download-opencolorio-configs) below). To run a development build, or the [Natron-Tests](https://github.com/NatronGitHub/Natron-Tests) suite (`runTests.sh <path to NatronRenderer>`, run from its `integration/` directory), set the environment that the packaged application normally provides (the CMake build generates `fonts.conf` in the build directory, from `Gui/Resources/etc/fonts/fonts.conf.in`), and `NATRON_DISK_CACHE_PATH` to a private directory for test runs (the default disk cache is shared by every build of the version):

```Shell
env FONTCONFIG_FILE=$NATRON_SRC/build/App/Resources/etc/fonts/fonts.conf \
    OCIO=$NATRON_SRC/OpenColorIO-Configs/blender/config.ocio \
    OFX_PLUGIN_PATH=~/OFX/Natron-release NATRON_PLUGIN_PATH=$NATRON_SRC/Gui/Resources/PyPlugs \
    build/App/Natron.app/Contents/MacOS/Natron
```

Clear the OFX plugin cache (`~/Library/Caches/INRIA/Natron`) after rebuilding plugins. The plugin reference pages of the documentation are generated with `tools/genStaticDocs.sh` (see `Documentation/README-Natron-documentation.md`).

#### Notes for older systems

Natron 2.6 runs on macOS 14 or later, on arm64 and x86_64. The x86_64 (Intel) release DMG is built on GitHub's `macos-15-intel` runner (`.github/workflows/macos_x86_64.yml`), as the arm64 one is on `macos-15` (`macos_arm64.yml`). By hand, x86_64 builds are made with the MacPorts steps above on an Intel Mac, or in a macOS VM on one: due to the macOS Software License Agreement, macOS may only be virtualized on Mac hardware. To keep such a VM small, keep only macOS and the Command Line Tools in it and put `/opt` on a sparsebundle disk image stored on the host. Create it on the host with Disk Utility, using a name without spaces (MacPorts doesn't support paths with spaces), e.g. `opt`, with a maximum size of about 100 GB. In the guest, mount the host share (`open smb://<host-ip>/<user>`), attach the image with `sudo hdiutil attach -owners on /Volumes/<user>/path/to/opt.sparsebundle`, and link it: `sudo rmdir /opt; sudo ln -s /Volumes/opt /`.

The notes for building on much older systems (OS X 10.6 universal builds, libc++ on older systems, OS X 10.9 VMs with Xcode 6.2) are in the RB-2.5 branch of `INSTALL_MACOS.md`.

## macOS packaging tools

In addition to the compile-time dependencies above, building the distributable
`.dmg` with `tools/jenkins/launchBuildMain.sh` requires a few extra tools. They
are verified early by the build script (the `PKGOS = OSX` check in
`launchBuildMain.sh`), so a missing tool fails fast with a clear message instead
of after a multi-hour build:

- **dmgbuild** — writes the DMG window background and icon layout directly into
  the disk image's `.DS_Store`, without driving Finder (the old AppleScript
  approach needs GUI Automation / TCC permission and fails in headless or
  unprivileged sessions). With MacPorts, install the port and link the
  versioned script (the port only installs `dmgbuild-3.11`):

  ```Shell
  sudo port -v -N install py311-dmgbuild
  sudo ln -sfn dmgbuild-3.11 /opt/local/bin/dmgbuild
  ```

  Otherwise, install it with pip: `python3 -m pip install dmgbuild`.

- **oiiotool** — provided by the `openimageio` port (already installed as a
  Natron dependency); used to contrast-reduce the DMG background image.
- **sips** — part of macOS; used to read the background image dimensions.

If you add a new macOS build/packaging dependency, add it to the early check in
`launchBuildMain.sh` and document it here.

## Download OpenColorIO-Configs

The OCIO configs are not in the Natron repository: they are the archive of a `Natron-v<version>` tag of [NatronGitHub/OpenColorIO-Configs](https://github.com/NatronGitHub/OpenColorIO-Configs/tags), the version that this source tree uses. In a git clone of Natron, from its root, this command downloads that archive and unpacks it into `OpenColorIO-Configs`, with wget or curl:

```Shell
.github/workflows/download_test_data.sh ocio OpenColorIO-Configs
```

The script is only in a git clone (source archives leave out `.github`). From a source archive, download instead the `.tar.gz` archive of the latest `Natron-v<X.Y>` or `Natron-v<X.Y>_r<N>` tag of the [tags page](https://github.com/NatronGitHub/OpenColorIO-Configs/tags) for your Natron version X.Y, unpack it at the root of the source tree, and rename its folder `OpenColorIO-Configs`.

## Building with CMake

CMake, with the Ninja generator (MacPorts `ninja`, installed with the build tools of section 6), is the supported build; the Xcode generator below is an alternative for working in Xcode. It builds with Qt 5 and PySide2 by default; `-DNATRON_QT6=ON` selects Qt 6 and PySide6 (not covered by the macOS CI; following the Python version policy, use Python 3.13 with it, i.e. MacPorts `python313` and `py313-pyside6`, and `-DPython3_EXECUTABLE=/opt/local/bin/python3.13`). Other options: `-DCMAKE_BUILD_TYPE=Debug|Release|RelWithDebInfo`, `-DNATRON_BUILD_TESTS=OFF` (skip the unit tests), `-DNATRON_SYSTEM_LIBS=ON` (use system copies of the libraries in `libs/`). `cmake --install build --prefix <dir>` installs Natron; `-DNATRON_INSTALL_LAYOUT=PORTABLE` installs a self-contained `Natron.app`, as the release scripts do (see `Documentation/source/maintainers/building.rst`).

### On MacPorts

MacPorts' `py311-pyside2` has no CMake config files: CMake then finds Shiboken2 and PySide2 through `Python3_EXECUTABLE` (see `cmake/PySide2FromPython.cmake`). Build with the system (Apple) clang and the MacPorts libraries, from `$NATRON_SRC`, with Homebrew off the `PATH`:

```Shell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_C_COMPILER=/usr/bin/clang -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
    -DCMAKE_PREFIX_PATH="/opt/local/libexec/qt5;/opt/local" -DBoost_ROOT=/opt/local/libexec/boost/1.91 \
    -DPython3_EXECUTABLE=/opt/local/bin/python3.11
cmake --build build -j$(sysctl -n hw.ncpu)
(cd build && env OFX_PLUGIN_PATH=$HOME/OFX/Natron-release OCIO=$NATRON_SRC/OpenColorIO-Configs/blender/config.ocio ctest -V)
```

These are the macOS CI job's commands (`.github/workflows/ci.yml`), except that CI has no OFX plug-ins: it leaves `OFX_PLUGIN_PATH` unset and skips the tests that need them with `GTEST_FILTER='-BaseTest.*'` in the `ctest` environment.

The shiboken2 generator parses the headers with its own libclang (LLVM 18 for PySide2 5.15; the overlay's qt5-qttools also uses LLVM 18, so that the SDK has one MacPorts clang), which lacks some builtins and macros that the libc++ headers of newer SDKs use (`__builtin_clzg`, `__GCC_DESTRUCTIVE_SIZE`, in the macOS 27 SDK of Xcode 27). `Global/ShibokenClangCompat.h` provides parse-only stand-ins for them, so the macOS 27 SDK works with no workaround. If a newer SDK makes the bindings fail with `use of undeclared identifier` (a `__builtin_...` or a predefined macro such as `__GCC_...`), add the builtin or macro to that header. For an error that a macro can't fix (for example a type trait such as `__is_nothrow_convertible`), use an older SDK: export `SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.sdk` for both the configure and `cmake --build`, not only at configure time, since shiboken runs during the build. The same applies to `launchBuildMain.sh`. This doesn't work with the Xcode generator (see below).

### Xcode

Natron ships no Xcode project: generate one with CMake, then open it:

```Shell
cmake -S . -B build-xcode -G Xcode \
    -DCMAKE_PREFIX_PATH="/opt/local/libexec/qt5;/opt/local" -DBoost_ROOT=/opt/local/libexec/boost/1.91 \
    -DPython3_EXECUTABLE=/opt/local/bin/python3.11
open build-xcode/Natron.xcodeproj
```

The compiler options are not needed: the project uses Xcode's clang. Natron's debug definitions (`DEBUG`, `qDebug()` output) follow the Debug or Release configuration chosen in Xcode.

The Xcode generator needs a full Xcode and uses its SDK. With `SDKROOT` or `CMAKE_OSX_SYSROOT` set to a Command Line Tools SDK, CMake finds no compiler, so the `SDKROOT` fallback above for shiboken2 doesn't work here: use the Ninja build.

To build the plug-ins in Xcode, generate a project with their CMake build in the same way (`cmake -S . -B build-xcode -G Xcode`). Older plug-in sources ship hand-made Xcode projects, which need "Source Trees" variables set in Xcode's preferences: use CMake instead.

## Testing

The unit tests are built with Natron (`NATRON_BUILD_TESTS`, on by default) and run with `ctest` (see [Building with CMake](#building-with-cmake)).

The render regression tests are in [Natron-Tests](https://github.com/NatronGitHub/Natron-Tests); `launchBuildMain.sh` runs them with `UNIT_TESTS=true`.

## Generating Python bindings

The CMake build generates the Python bindings during the build: nothing to do.

## OpenFX plugins

With MacPorts, build the plugins as in "Developing with the MacPorts SDK" above, or as `tools/jenkins/build-plugins.sh` does. Each plugin repository's `README.md` has its own build instructions, and its CI workflows in `.github/workflows` show a complete build.
