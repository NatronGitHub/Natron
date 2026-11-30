# Automated macOS builds with tart

These scripts build Natron for macOS in [tart](https://tart.run) virtual machines on an Apple Silicon Mac. They are the macOS counterpart of `tools/docker`:

| | Docker (Linux) | tart (macOS) |
|---|---|---|
| SDK image (all build dependencies) | `natron-sdk` | `natron-sdk.sh` → local image `natron-sdk-sonoma` |
| build | `natron-build` | `natron-build.sh` |
| regression tests of a DMG on a bare macOS | | `natron-test.sh` |

The SDK image runs **macOS 14 Sonoma**, the oldest macOS that Natron 2.6 supports and the distribution baseline (maintainer decision, 2026-11-21), and everything in it is built for macOS 14.0. It starts from the stock `ghcr.io/cirruslabs/macos-sonoma-base` image (pinned by digest in `tools/jenkins/macos-release.sh`), and has **no Xcode**: only the Command Line Tools for Xcode 15.3, with the macOS 14.4 SDK and Apple clang 15.0.0. Since it runs macOS 14, MacPorts' binary archives (built for the macOS they were made on) are used where they exist; MacPorts has `macosx_deployment_target 14.0` in `macports.conf`, OSMesa/LLVM are built with `MACOSX_DEPLOYMENT_TARGET=14.0`, and `tools/jenkins/common.sh` builds Natron and the plug-ins for 14.0. The SDK is installed with the same procedure as the MacPorts section of `INSTALL_MACOS.md`, which describes every step from the base image: Homebrew removed, Command Line Tools, MacPorts + the `tools/MacPorts` overlay, OSMesa/LLVM (Mesa 25.0.7, LLVM 19.1.7) via [osmesa-install](https://github.com/devernay/osmesa-install), MacPorts' `libomp` (Natron and the plug-ins are built with Apple clang) and the MacPorts clang matching the OS (for the qmake fallback), libraries, Qt5/PySide2, and the DMG tools. (GitHub's CI uses `macos-15` runners, because GitHub has no macOS 14 runners; the release is built here, on macOS 14.)

## Requirements

**The host must be a Mac with Apple Silicon.** tart is a thin layer over Apple's Virtualization.framework, so it does not run on Intel Macs, Linux or Windows. The guests it can run are macOS 12 or later (arm64) and arm64 Linux. That means:

- These scripts only produce **arm64 macOS** builds. The **x86_64** DMG is built on GitHub's Intel runners, with the same `provision.sh` (see [The x86_64 DMG on GitHub](#the-x86_64-dmg-on-github)). Builds or tests on macOS 11 or older (e.g. 10.15) need an Intel Mac or a VM on one (see the notes for older systems in `INSTALL_MACOS.md`).
- Linux and Windows releases are not built here: use `tools/docker` (Linux) and the MSYS2 builds (Windows).

Other requirements:

- `tart` (`brew install cirruslabs/cli/tart`).
- rsync 3 (`brew install rsync` or `sudo port install rsync`). macOS's own `/usr/bin/rsync` (openrsync) can't copy to IPv6 addresses.
- `sshpass`, used once to install the SSH key (`brew install hudochenkov/sshpass/sshpass`).
- About 30 GB to download the base image the first time (`natron-sdk.sh create` pulls the pinned image), plus up to `VM_DISK` (250 GB, sparse) per VM. The finished SDK image takes about 30 GB on disk (`du -sh ~/.tart/vms/natron-sdk-sonoma`). With 6 CPUs, `natron-sdk.sh create` took 70 minutes on 2026-11-21 (most ports come from binary archives; libs 26 and python_qt 13 minutes), `natron-build.sh` 26 minutes, and `natron-test.sh` about 10 minutes.
- The Natron checkout containing these scripts. Optionally, `../osmesa-install` next to it (its working copy is used); otherwise it is cloned from GitHub inside the VM.

## Build or update the SDK image

```sh
tools/tart/natron-sdk.sh create          # from the cirruslabs base image; resumable; takes hours
tools/tart/natron-sdk.sh update [STEP…]  # MacPorts pkg if MACPORTS_VERSION changed, port sync, overlay,
                                         # pinned ports, upgrade outdated ports; STEPs are re-run
tools/tart/natron-sdk.sh push ghcr.io/<org>/natron-sdk-sonoma:<tag>   # optional, to share it
```

Both `create` and `update` work on a copy named `natron-sdk-sonoma-wip`. The image is replaced only when every step succeeded, and the previous image is kept as `natron-sdk-sonoma-prev`.

If a step fails, the `-wip` VM is left running. Fix the cause on the host (for example in `tools/MacPorts`), then resume with `natron-sdk.sh create`, for both `create` and `update` (an interrupted update is finished first): steps that already succeeded are skipped, and `REDO="step…"` re-runs some of them. `update` re-runs only new steps and the steps you name: after adding a port to an existing step (e.g. `libs`), run `natron-sdk.sh update libs`. The logs are in `~admin/provision-logs/<step>.log` inside the VM. To look at them, source `tart-common.sh` and run `vm_ssh natron-sdk-sonoma-wip`.

`create` starts with the steps that make the base image usable (see sections 0 and 1 of `INSTALL_MACOS.md`): `nobrew` removes Homebrew (the tart guest agent it installed is moved to `/usr/local/libexec`), and `clt` replaces the base image's Command Line Tools 16.2 (macOS 15.2 SDK) with the Command Line Tools for Xcode 15.3 (macOS 14.4 SDK), using `softwareupdate` (no Apple ID needed) with the system SOCKS proxy set for the install.

`create` and `update` also rebuild, from source and in dependency order, every installed port that has a Mach-O file built for a macOS newer than 14.0 (`step_rebuild_target`), and OSMesa/LLVM if they are, or if they are not Mesa 25.0.7 / LLVM 19.1.7 (`step_osmesa`). On the macOS 14 image this should find nothing: it is a safety net for binary archives built for a newer macOS, and for images built on a newer macOS (where `macports.conf` also gets `buildfromsource always`). A port still too new after its rebuild is listed in `~admin/provision-logs/rebuild_target.skip` and not rebuilt again until its version changes.

Before `update`, reintegrate upstream MacPorts changes into the overlay on the host (`tools/MacPorts/check.sh`, see `tools/MacPorts/skills/macports-natron-upgrade/SKILL.md`). The `update` step only warns when the overlay is out of date.

## Build Natron

```sh
tools/tart/natron-build.sh                 # RB-2.6, release, no tests
tools/tart/natron-build.sh -b RB-2.6 -t    # also run the unit/regression tests
tools/tart/natron-build.sh -s qmake        # build Natron with the deprecated qmake build
tools/tart/natron-build.sh -l COMMERCIAL   # a COMMERCIAL DMG, without GPL components (needs the ffmpeg-lgpl, libraw-lgpl and libheif-lgpl subports)
```

At the end, `check-minos.sh` checks that every Mach-O file in the DMG (the executables, the bundled dylibs and frameworks, the Python framework and modules, and the OFX bundles) has a minimum macOS (`minos`) of 14.0 or older (`MACOS_MIN`). The build fails otherwise, and the files are listed in `<dmg name>-minos.txt` next to the DMG. `check-minos.sh [-t TARGET] [-v] PATH…` also works on directories, files, or any other DMG.

Natron is built with CMake (`NATRON_BUILD_SYSTEM=cmake`, see `tools/jenkins/build-natron.sh`); `NATRON_EXTRA_CMAKE_FLAGS` in the environment is passed on to it.

Each build runs in a fresh clone of the SDK image. Clones are copy-on-write, so they are fast and small. The clone is deleted afterwards (`-k` keeps it, shut down). The results (`.dmg`, test results, logs) are copied to `./natron-builds/<vm-name>/`.

The files tracked by git under `tools/` are copied into the VM with their local changes, so uncommitted changes to `tools/jenkins` are tested. Changes to the `tools/MacPorts` overlay are published (`portindex`) but installed ports are not rebuilt: run `natron-sdk.sh update` for that. The Natron and plugin sources are checked out from GitHub by `launchBuildMain.sh`.

Only one Natron VM can run at a time: clones of an image share their IPv6 link-local address, so the scripts refuse to start a VM while another `natron-sdk-*`, `natron-build-*` or `natron-test-*` VM is running.

## Test a DMG on a bare macOS 14

**Required before every macOS release**, and the two result files are attached to the GitHub release next to the DMG, as for v2.5.0.

```sh
tools/tart/natron-test.sh natron-builds/<vm>/natron_github_RB2/1/Natron-*.dmg   # the full Natron-Tests suite
TEST=TestBlur tools/tart/natron-test.sh Natron-….dmg                            # a single test (results named <dmg>-partial-TestBlur-*)
```

This runs the [Natron-Tests](https://github.com/NatronGitHub/Natron-Tests) regression suite (`runTests.sh`, as `tools/jenkins/runUnitTests.sh` does, through `run-natron-tests.sh`) against the DMG's `NatronRenderer`, in a throw-away clone of the stock base image (`BASE_IMAGE`), not of the SDK image. In that clone the Command Line Tools are removed and Homebrew is moved away: no Xcode, no Command Line Tools, no MacPorts, no Homebrew, no Natron sources. Only `Natron.app`, copied from the DMG, and the Natron-Tests data are copied in, so a missing or too-new bundled library, or a missing resource (OCIO configs, fonts, Python modules) shows up. The tests use the `ffmpeg` and `idiff` bundled in `Natron.app`, macOS's `/bin/bash`, `curl` and `unzip`, and a small Perl `gtimeout`. The Spaceship and BayMax example projects that `runTests.sh` needs are downloaded from SourceForge once, on the host, into the Natron-Tests checkout. The Natron-Tests checkout is `$NATRON_TESTS_SRC` (default: `Natron-Tests` next to the Natron checkout, cloned if missing; `-n DIR`).

The results are written next to the DMG (`-o DIR` elsewhere), named as the release assets of previous versions: `<dmg name>-tests.txt` (one `Test : PASS`, `FAIL`, `KNOWN FAIL` or `UNEXPECTED PASS` line per test), `<dmg name>-tests-summary.txt` (the counts), `<dmg name>-unit_tests_failures.zip` (the failed tests' outputs and references, in a `<dmg name>-unit_tests_failures/` directory), and `<dmg name>-tests.log` (the output of `runTests.sh`). The clone is deleted afterwards (`-k` keeps it).

Known failures are listed in Natron-Tests itself, in `known_failures/common.txt` (all platforms), `known_failures/macos.txt` and `known_failures/arm64.txt` or `x86_64.txt` (see its `known_failures/README.md`); `natron-test.sh` stops if the Natron-Tests checkout has no `known_failures/common.txt`. `runTests.sh` reports the known failures as `KNOWN FAIL`, and a listed test that passes as `UNEXPECTED PASS` (the list must then be updated, and the error message says so). The exit status is 1 if a test fails that isn't a known failure, if a known failure passes (an unexpected pass), or if the suite didn't run. A failure accepted for a release goes into Natron-Tests' lists, with its issue, through a Natron-Tests pull request. `runTests.sh` uses a private, empty disk cache (`NATRON_DISK_CACHE_PATH`), so the results don't depend on what other builds left in the default cache.

## The x86_64 DMG on GitHub

`.github/workflows/macos_x86_64.yml` builds the x86_64 DMG on GitHub's `macos-15-intel` runner (4 CPUs, macOS 15, Xcode 16.4) every Sunday, on demand (`workflow_dispatch`), and on pre-release tags (`v*-alpha*`, `-beta*`, `-rc*`, `-RC*`, as `linux_packages.yml`), and runs Natron-Tests on it. Weekly and on-demand runs keep the DMG (artifact `Natron-macOS-x86_64-dmg`) and the test results (`Natron-macOS-x86_64-tests`) for 14 days; on a pre-release tag, both are attached to the GitHub release if the tests pass.

- **SDK.** `provision.sh` runs on the runner (its guard accepts GitHub-hosted runners) with the SDK steps minus `disk`, `nobrew` and `clt` (the runner's Xcode is used; its Homebrew in `/usr/local` is moved away first, because the compilers search `/usr/local/include` and `/usr/local/lib`). On macOS 15 MacPorts' binary archives are built for macOS 15, so `BUNDLE_ONLY_REBUILD=1` keeps `buildfromsource ifneeded` and makes `step_rebuild_target` rebuild from source only the ports whose files go into the DMG (`bundled_ports`: the libraries, Qt, Python and PySide2 ports, and the ports owning what they link, recursively), not the build tools (LLVM, Rust, GCC, CMake...). The overlay ports have no archives and are built from source anyway.
- **Stages.** From scratch this takes longer than GitHub's 6-hour job limit, so `macos_x86_64_sdk.yml` runs as up to 4 chained jobs (2 from scratch): each one runs `provision.sh` for at most `BUDGET_MINUTES`, stops it, and saves the whole state (`/opt/local` with MacPorts' build directories, `/opt/osmesa`, `/opt/llvm`, the done markers) as an artifact that the next job restores; MacPorts resumes the interrupted build. The job that finishes saves the SDK as the artifact `natron-sdk-macos-x86_64-<key>` (kept 90 days), where the key is a hash of `tools/MacPorts`, `provision.sh`, `check-minos.sh`, `macos-release.sh` and `macos_x86_64_sdk.sh` (its list of SDK steps).
- **Reuse.** A Linux job looks for the SDK artifacts of earlier runs, so a reused SDK holds no macOS runner. A run reuses the SDK of the same key if it is less than 30 days old; otherwise it updates the newest SDK of the branch or of the default branch (`provision.sh update`, then the SDK steps), and only builds from scratch if there is none. The `sdk` input of `workflow_dispatch` forces `update` or `scratch`. The DMG itself is built in every run: MacPorts and the runner image are rolling.
- **DMG.** `provision.sh sync fixups build`, as `natron-build.sh`, with this commit: `launchBuildMain.sh` builds Natron and the plug-ins with CMake for macOS 14.0 and checks the DMG with `check-minos.sh`.
- **Tests.** On a fresh runner of the latest Intel macOS (`macos-26-intel`), with Homebrew moved away and no `/opt/local`: `run-natron-tests.sh`, the script that `natron-test.sh` runs in its VM, with the same result files.
- **Limits, compared with the arm64 tart builds.** The SDK and the DMG are built with Xcode 16.4's macOS 15.5 SDK (deployment target 14.0), not the Command Line Tools 15.3; the Xcode version is not part of the SDK key (the `osmesa-install` commit is: `NATRON_OSMESA_INSTALL_COMMIT` in `macos-release.sh`). The tests run on macOS 26, not 14 (GitHub retired its macOS 14 images), and the runner keeps Xcode, so problems that only show on macOS 14 or without the Command Line Tools are not caught there. A tag run builds the tagged commit as a snapshot (`launchBuildMain.sh` without `RELEASE_TAG`: the plug-ins come from the branches that Natron selects, not from `Natron-x.y.z` tags, which don't exist for 2.6 pre-releases yet), as the Windows installer workflow does.

## Test the arm64 DMG on GitHub's latest macOS

`natron-test.sh` tests on macOS 14, the oldest supported macOS. `.github/workflows/macos_arm64.yml` runs the same tests (`run-natron-tests.sh`, through `macos_dmg_tests.yml`, which `macos_x86_64.yml` uses too) on a clean `macos-26` runner, the latest macOS arm64 that GitHub offers: it downloads the DMG, mounts it, copies `Natron.app` out of it as a user would, moves Homebrew (`/opt/homebrew` and `/usr/local`) and `/Library/Frameworks/Python.framework` away (there is no MacPorts), and runs the whole Natron-Tests suite with its known failures. This checks that the macOS 14 build runs on the newest macOS. The DMG is built here, not on GitHub, so it has to be uploaded first:

- **Pre-release (`v*-alpha*`, `-beta*`, `-rc*`, `-RC*`).** Attach the DMG to the GitHub release of the tag, then run the tests on it:

  ```sh
  gh release upload v2.6.0-rc1 natron-builds/<vm>/natron_github_RB2/1/Natron-*-macOS14-arm64.dmg
  gh workflow run macos_arm64.yml -f dmg=v2.6.0-rc1
  ```

  The release of a pre-release tag is created by the other release workflows (`attach_to_prerelease.sh`); if it doesn't exist yet, `gh release create v2.6.0-rc1 --verify-tag --prerelease` creates it. With `dmg=TAG`, the workflow takes the release's `*-arm64.dmg` asset (`dmg=TAG/ASSET` for another one), and when the tests pass on an arm64 DMG it attaches `<dmg name>-tests.txt`, `-tests-summary.txt` and `-unit_tests_failures.zip` to the release, as `macos_x86_64.yml` does for the x86_64 DMG (`-f attach=false` to only test). The push of a pre-release tag also starts the workflow, which runs the tests only if the DMG is already attached (a build takes longer than that, so this usually ends with a notice). An on-demand run uses the workflow and `run-natron-tests.sh` of the branch it runs on (RB-2.6 by default), and Natron-Tests master, not those of the tag.
- **The weekly `natron_testing` pre-release (RB-2.6).** Upload the DMG under its stable name, with its `.sha256` and its `-commit.txt` (the Natron commit, the build name, and where it was built, one per line, as the workflows write it for the other packages), then run the tests on RB-2.6, which replace the arm64 test results of `natron_testing` (`Natron-RB-2.6-macOS-arm64-tests-summary.txt`, `-tests.txt`, `-tests-failures.zip`), passed or not (see "The natron_testing pre-release" in `Documentation/source/maintainers/github-builds.rst`). Until that run publishes them, the new DMG sits next to the results of the previous one; if Natron-Tests doesn't finish, the run deletes the old results. As a bash script run from the Natron checkout (for `git rev-parse`), with `dmg` set to the one DMG to publish:

  ```sh
  dmg=natron-builds/<vm>/natron_github_RB2/1/Natron-RB-2.6-<date>-<commit>-macOS14-arm64.dmg
  [ -f "$dmg" ] || { echo "no DMG $dmg"; exit 1; }
  build=$(basename "$dmg" .dmg)
  short=${build%-macOS*}; short=${short##*-}  # the Natron commit in the DMG name
  commit=$(git rev-parse --verify "$short^{commit}") || { echo "$short: not a commit of this checkout"; exit 1; }
  cp "$dmg" Natron-RB-2.6-macOS-arm64.dmg
  shasum -a 256 Natron-RB-2.6-macOS-arm64.dmg > Natron-RB-2.6-macOS-arm64.dmg.sha256
  printf '%s\n' "$commit" "$build" "built in a clean macOS 14 tart VM (tools/tart)" > Natron-RB-2.6-macOS-arm64-commit.txt
  gh release upload natron_testing --clobber Natron-RB-2.6-macOS-arm64.dmg Natron-RB-2.6-macOS-arm64.dmg.sha256 Natron-RB-2.6-macOS-arm64-commit.txt
  gh workflow run macos_arm64.yml --ref RB-2.6 -f dmg=natron_testing
  ```
- **Any other build.** Upload it to a draft release, which only the repository's maintainers can see, and give the draft's tag and the asset name (the workflow's download job has `contents: write`, which it needs to see drafts); nothing is attached to a draft:

  ```sh
  gh release create macos-dmg-tests --draft --title "macOS DMGs to test (draft, never published)" --notes "" || true
  gh release upload macos-dmg-tests --clobber Natron-….dmg
  gh workflow run macos_arm64.yml -f dmg=macos-dmg-tests/Natron-….dmg
  ```

  The DMG can also be a workflow run artifact (`dmg=RUN_ID/ARTIFACT`) or the `https://` URL of a `.dmg` file.

The results are kept as the artifact `Natron-macOS-arm64-tests` (14 days): `gh run download <run id> -n Natron-macOS-arm64-tests`. An x86_64 DMG given to `macos_arm64.yml` runs under Rosetta, as a smoke test of the workflow only; `run-natron-tests.sh` takes the known failures of the app's architecture (`KNOWN_FAILURES_ARCH`), not the runner's.

## Settings

Environment variables (see `tart-common.sh`): `BASE_IMAGE` (default `NATRON_MACOS_BASE_IMAGE` in `tools/jenkins/macos-release.sh`, pinned by digest for reproducible release images; `BASE_IMAGE=ghcr.io/cirruslabs/macos-sonoma-base:latest` tries the newest one), `SDK_IMAGE`, `VM_CPU` (8), `VM_MEMORY` (16384 MB), `VM_DISK` (250 GB), `TART_KEY` (`~/.ssh/natron-tart_ed25519`), `OSMESA_INSTALL_SRC`, `NATRON_TESTS_SRC`, `TEST_TIMEOUT` (14400 s, natron-test.sh), `GUEST_PROXY_ALLOW` (`*:80 *:443`), and `RSYNC`. `MACPORTS_VERSION` and the Python version (`pyver`, 3.11) are at the top of `provision.sh`; the macOS target (14.0), the Command Line Tools version (15.3) and the base image are in `tools/jenkins/macos-release.sh`. On an SDK image made with an older Python, `natron-sdk.sh update` installs the new Python ports and switches `openimageio`'s python variant (`step_python_migrate`). Runtime files (address cache, VM logs) go to `$TMPDIR/natron-tart` (`TART_RUN`); SSH control sockets go to `/tmp/natron-tart-$UID` (`TART_SOCK`), because macOS's `$TMPDIR` path is too long for a Unix socket. Only one `natron-sdk.sh`, `natron-build.sh` or `natron-test.sh` runs at a time (lock in that directory).

## Networking

The scripts don't rely on the VM getting an IPv4 address. On hosts with corporate network filters (seen on a macOS 27 host with Cisco Secure Client, CrowdStrike and endpoint filters), the guest gets no DHCP lease and the NAT forwards nothing, even though the vmnet bridge and IPv6 work. So:

- `softwareupdate` ignores `ALL_PROXY`: `provision.sh`'s `clt` step sets the system SOCKS proxy (`networksetup`, on every network service) for the install of the Command Line Tools, and turns it off afterwards (and in the `fixups` step).
- the guest is reached at its IPv4 address when it gets one within a minute, otherwise at its IPv6 link-local address on the vmnet bridge, which is found with `tart exec` (the cirruslabs guest agent). The scripts check that ssh really reaches the expected VM.
- internet access goes through a reverse SOCKS proxy carried by the SSH connection (`ssh -R 127.0.0.1:1080 -o PermitRemoteOpen='*:80 *:443' admin@<address>`; by hand, see section 0 of `INSTALL_MACOS.md`), listening on the guest's loopback only. `provision.sh` passes it as `ALL_PROXY=socks5h://127.0.0.1:1080` to curl, git, MacPorts (`sudo env ALL_PROXY=…`) and osmesa-install. pip can't use SOCKS proxies, so the build step runs `privoxy` on the guest's loopback (HTTP → SOCKS) for it, and QtPy is fetched with curl and installed offline.
- MacPorts syncs its ports tree from `https://distfiles.macports.org/ports.tar.gz` (`port sync`) instead of rsync, which can't use a SOCKS proxy. MacPorts itself is installed and upgraded from the official `.pkg` (`MACPORTS_VERSION` in `provision.sh`).

## Security notes

- The VMs use tart's default shared (NAT) network: they can only be reached from the host, not from the LAN. Don't attach them to a bridged network.
- The SOCKS proxy opens no port on the host, but whatever runs in the guest (port builds, pip, build scripts) can reach, through the host, anything the host can reach on the allowed ports: the internet, but also services on the host's loopback and the intranet or VPN. `GUEST_PROXY_ALLOW` (passed to ssh's `PermitRemoteOpen`) limits the destinations to ports 80 and 443 by default.
- The cirruslabs images have the well-known `admin`/`admin` account with passwordless sudo, and they log in automatically. The scripts use the password once to install a dedicated SSH key, then log in with the key. The account and its password are still in the SDK image.
- Downloads are verified: the MacPorts `.pkg` (checksum and Developer ID signature of the MacPorts release manager), the QtPy wheel (pinned sha256), and the G'MIC sources (sha256 pinned in openfx-gmic's sources: its `Makefile` today, `gmic_sources.txt` after openfx-gmic#263; checked by its CMake build, which `build-plugins.sh` uses).
- Only files tracked by git under `tools/` are copied from the Natron checkout, and the copies are removed from the image at the end of `create`/`update`. `push` publishes the image, including the default credentials above: check the registry's visibility first.
