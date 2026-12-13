# Automated macOS builds with tart

These scripts build Natron for macOS in [tart](https://tart.run) virtual machines on an Apple Silicon Mac. They are the macOS counterpart of `tools/docker`.

**tart is not part of the release path** (maintainer decision, #2047, 2026-11-28): every macOS release DMG, arm64 and x86_64, is built on GitHub's `macos-15` runners for macOS 14, with a MacPorts and OSMesa SDK built for macOS 14 (see [The DMGs on GitHub](#the-dmgs-on-github)). These scripts were used once, to validate the GitHub-built arm64 DMG on a clean macOS 14 before the switch, and stay a maintainer tool: to check the DMGs of each beta, rc and final release on the oldest supported macOS (`natron-test.sh`), or to build an arm64 DMG locally.

| | Docker (Linux) | tart (macOS) |
|---|---|---|
| SDK image (all build dependencies) | `natron-sdk` | `natron-sdk.sh` → local image `natron-sdk-sonoma` |
| build | `natron-build` | `natron-build.sh` |
| regression tests of a DMG on a bare macOS | | `natron-test.sh` |

The SDK image runs **macOS 14 Sonoma**, the oldest macOS that Natron 2.6 supports and the distribution baseline (maintainer decision, 2026-11-21), and everything in it is built for macOS 14.0. It starts from the stock `ghcr.io/cirruslabs/macos-sonoma-base` image (pinned by digest in `tools/jenkins/macos-release.sh`), and has **no Xcode**: only the Command Line Tools for Xcode 15.3, with the macOS 14.4 SDK and Apple clang 15.0.0. Since it runs macOS 14, MacPorts' binary archives (built for the macOS they were made on) are used where they exist; MacPorts has `macosx_deployment_target 14.0` in `macports.conf`, OSMesa/LLVM are built with `MACOSX_DEPLOYMENT_TARGET=14.0`, and `tools/jenkins/common.sh` builds Natron and the plug-ins for 14.0. The SDK is installed with the same procedure as the MacPorts section of `INSTALL_MACOS.md`, which describes every step from the base image: Homebrew removed, Command Line Tools, MacPorts + the `tools/MacPorts` overlay, OSMesa/LLVM (Mesa 25.0.7, LLVM 19.1.7) via [osmesa-install](https://github.com/devernay/osmesa-install), MacPorts' `libomp` (Natron and the plug-ins are built with Apple clang) and the MacPorts clang matching the OS (for `NATRON_MACOS_CLANG=macports`), libraries, Qt5/PySide2, and the DMG tools. (GitHub has no macOS 14 runners: the release DMGs are made on macOS 15 for macOS 14.0; this image, on macOS 14 itself, is a maintainer tool.)

## Requirements

**The host must be a Mac with Apple Silicon.** tart is a thin layer over Apple's Virtualization.framework, so it does not run on Intel Macs, Linux or Windows. The guests it can run are macOS 12 or later (arm64) and arm64 Linux. That means:

- These scripts only produce **arm64 macOS** builds. Both DMGs, **arm64** and **x86_64**, are also built on GitHub's runners, with the same `provision.sh` (see [The DMGs on GitHub](#the-dmgs-on-github)). Builds or tests on macOS 11 or older (e.g. 10.15) need an Intel Mac or a VM on one (see the notes for older systems in `INSTALL_MACOS.md`).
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

Both `create` and `update` work on a copy named `natron-sdk-sonoma-wip`. The image is replaced only when every step succeeded, and the previous image is kept as `natron-sdk-sonoma-prev`. Before that, they list the sources of every active port in `~admin/natron-sdk-sources` inside the image (`tools/license/source-archive.sh collect -S`, which only works where the SDK was provisioned, at the host checkout's commit). The image holds GPL and LGPL code: before sharing it with `push`, stage that directory on SourceForge (see "The corresponding source of the packages" in `Documentation/source/maintainers/sdk-source-mirror.rst`), from an image made from a clean checkout of a published commit (`tools/` is copied with its local changes).

If a step fails, the `-wip` VM is left running. Fix the cause on the host (for example in `tools/MacPorts`), then resume with `natron-sdk.sh create`, for both `create` and `update` (an interrupted update is finished first): steps that already succeeded are skipped, and `REDO="step…"` re-runs some of them. `update` re-runs only new steps and the steps you name: after adding a port to an existing step (e.g. `libs`), run `natron-sdk.sh update libs`. The logs are in `~admin/provision-logs/<step>.log` inside the VM. To look at them, source `tart-common.sh` and run `vm_ssh natron-sdk-sonoma-wip`.

`create` starts with the steps that make the base image usable (see sections 0 and 1 of `INSTALL_MACOS.md`): `nobrew` removes Homebrew (the tart guest agent it installed is moved to `/usr/local/libexec`), and `clt` replaces the base image's Command Line Tools 16.2 (macOS 15.2 SDK) with the Command Line Tools for Xcode 15.3 (macOS 14.4 SDK), using `softwareupdate` (no Apple ID needed) with the system SOCKS proxy set for the install.

`create` and `update` also rebuild, from source and in dependency order, every installed port that has a Mach-O file built for a macOS newer than 14.0 (`step_rebuild_target`), and OSMesa/LLVM if they are, or if they are not Mesa 25.0.7 / LLVM 19.1.7 (`step_osmesa`). On the macOS 14 image this should find nothing: it is a safety net for binary archives built for a newer macOS, and for images built on a newer macOS (where `macports.conf` also gets `buildfromsource always`). A port still too new after its rebuild is listed in `~admin/provision-logs/rebuild_target.skip` and not rebuilt again until its version changes.

Before `update`, reintegrate upstream MacPorts changes into the overlay on the host (`tools/MacPorts/check.sh`, see `tools/MacPorts/skills/macports-natron-upgrade/SKILL.md`). The `update` step only warns when the overlay is out of date.

## Build Natron

```sh
tools/tart/natron-build.sh                 # RB-2.6, release, no tests
tools/tart/natron-build.sh -b RB-2.6 -t    # also run the unit/regression tests
tools/tart/natron-build.sh -l COMMERCIAL   # a COMMERCIAL DMG, without GPL components (needs the ffmpeg-lgpl, libraw-lgpl and libheif-lgpl subports)
```

At the end, `check-minos.sh` checks that every Mach-O file in the DMG (the executables, the bundled dylibs and frameworks, the Python framework and modules, and the OFX bundles) has a minimum macOS (`minos`) of 14.0 or older (`MACOS_MIN`). The build fails otherwise, and the files are listed in `<dmg name>-minos.txt` next to the DMG. `check-minos.sh [-t TARGET] [-v] PATH…` also works on directories, files, or any other DMG.

Natron is built with CMake (see `tools/jenkins/build-natron.sh`); `NATRON_EXTRA_CMAKE_FLAGS` in the environment is passed on to it.

Each build runs in a fresh clone of the SDK image. Clones are copy-on-write, so they are fast and small. The clone is deleted afterwards (`-k` keeps it, shut down). The results (`.dmg`, test results, logs) are copied to `./natron-builds/<vm-name>/`.

The files tracked by git under `tools/` are copied into the VM with their local changes, so uncommitted changes to `tools/jenkins` are tested. Changes to the `tools/MacPorts` overlay are published (`portindex`) but installed ports are not rebuilt: run `natron-sdk.sh update` for that. The Natron and plugin sources are checked out from GitHub by `launchBuildMain.sh`.

Only one Natron VM can run at a time: clones of an image share their IPv6 link-local address, so the scripts refuse to start a VM while another `natron-sdk-*`, `natron-build-*` or `natron-test-*` VM is running.

## Test a DMG on a bare macOS 14

**For beta, rc and final releases only** (maintainer decision, 2026-12-01; not for alphas): once the DMGs are attached to the GitHub release of the tag (on a pre-release tag, by its `macos_arm64.yml` and `macos_x86_64.yml` runs), and before the release is announced, download them and run `natron-test.sh` on the arm64 DMG; the x86_64 DMG is tested too, under Rosetta in the arm64 VM. Test the attached DMGs, not one built before the tag: the tag run rebuilds them, with the plug-ins at the branch heads of that moment. If a test fails, withdraw the DMGs from the release (`gh release delete-asset`) until it is fixed.

```sh
gh release download v2.6.0-beta1 -R NatronGitHub/Natron -p '*macOS*.dmg' -D /tmp/natron-dmgs
tools/tart/natron-test.sh /tmp/natron-dmgs/Natron-…-arm64.dmg
tools/tart/natron-test.sh /tmp/natron-dmgs/Natron-…-x86_64.dmg                  # under Rosetta
```

 Weekly builds are tested on GitHub's runners only (see [The DMGs on GitHub](#the-dmgs-on-github)). The result files are named as the release assets of v2.5.0.

```sh
tools/tart/natron-test.sh natron-builds/<vm>/natron_github_RB2/1/Natron-*.dmg   # the full Natron-Tests suite
TEST=TestBlur tools/tart/natron-test.sh Natron-….dmg                            # a single test (results named <dmg>-partial-TestBlur-*)
```

This runs the [Natron-Tests](https://github.com/NatronGitHub/Natron-Tests) regression suite (`runTests.sh`, as `tools/jenkins/runUnitTests.sh` does, through `run-natron-tests.sh`) against the DMG's `NatronRenderer`, in a throw-away clone of a really clean macOS 14: cirruslabs' `macos-sonoma-vanilla` image (`TEST_BASE_IMAGE` in `tart-common.sh`, pinned by digest; `-i IMAGE` overrides it), not the base image of the SDK (`BASE_IMAGE`, with Homebrew, its tools and the tart guest agent) nor the SDK image. The vanilla image is a stock macOS with the `admin` account (password `admin`, passwordless `sudo`, SSH on) and the Command Line Tools, which `natron-test.sh` removes: no Xcode, no Command Line Tools, no MacPorts, no Homebrew, no Natron sources. It then stops if `xcode-select -p` finds developer tools, or if `/opt/homebrew`, `/usr/local/bin/brew` or `/opt/local` or `/Library/Frameworks/Python.framework` exist, which catches a wrong image. For an x86_64 DMG it installs Rosetta (`softwareupdate --install-rosetta`, through the guest's SOCKS proxy). Only `Natron.app`, copied from the DMG, and the Natron-Tests data are copied in, so a missing or too-new bundled library, or a missing resource (OCIO configs, fonts, Python modules) shows up. The tests use the `ffmpeg` and `idiff` bundled in `Natron.app`, and only tools of a stock macOS 14: `/bin/bash`, `curl`, `unzip`, `zip`, `file`, `hdiutil`, `ditto`, `rsync` (the receiving side of the copies) and a small Perl `gtimeout`. The Natron-Tests data are those of a ref on GitHub (default `master`), as in CI: `natron-test.sh` fetches it from `$NATRON_TESTS_URL` and copies a `git archive` export of it into the VM. `-r REF` (or `NATRON_TESTS_REF`) tests another branch, a tag or a full commit sha, as CI's `natron_tests_ref`: e.g. the commit recorded in an earlier summary, to repeat a run. To test the branch of a Natron-Tests pull request from a fork, also set `NATRON_TESTS_URL` to the fork. The host's clone, `$NATRON_TESTS_SRC` (default: `Natron-Tests` next to the Natron checkout, cloned if missing; `-n DIR`), only holds the git objects: its working tree is never copied, so a clone that is behind or has local changes doesn't change the result (a run with a checkout 20 commits behind master once showed 11 false failures on macOS 14). The commit is fetched into `refs/natron-test/fetched`, so the clone's branches are not touched. The commit tested is logged, and written at the end of `<dmg name>-tests-summary.txt`. The Spaceship and BayMax example projects that `runTests.sh` needs are downloaded from SourceForge once, on the host, into the clone (as untracked files), and copied into the export.

The results are written next to the DMG (`-o DIR` elsewhere), named as the release assets of previous versions: `<dmg name>-tests.txt` (one `Test : PASS`, `FAIL`, `KNOWN FAIL` or `UNEXPECTED PASS` line per test), `<dmg name>-tests-summary.txt` (the counts, and the Natron-Tests commit), `<dmg name>-unit_tests_failures.zip` (the failed tests' outputs and references, in a `<dmg name>-unit_tests_failures/` directory), and `<dmg name>-tests.log` (the output of `runTests.sh`). The clone is deleted afterwards (`-k` keeps it).

The suite is Natron-Tests' `integration/` directory. Known failures are listed in Natron-Tests itself, in `integration/known_failures/common.txt` (all platforms), `integration/known_failures/macos.txt` and `integration/known_failures/arm64.txt` or `x86_64.txt` (see its `integration/known_failures/README.md`); `natron-test.sh` stops if the Natron-Tests checkout has no `integration/known_failures/common.txt`. `runTests.sh` reports the known failures as `KNOWN FAIL`, and a listed test that passes as `UNEXPECTED PASS` (the list must then be updated, and the error message says so). The exit status is 1 if a test fails that isn't a known failure, if a known failure passes (an unexpected pass), or if the suite didn't run. A failure accepted for a release goes into Natron-Tests' lists, with its issue, through a Natron-Tests pull request. `runTests.sh` uses a private, empty disk cache (`NATRON_DISK_CACHE_PATH`), so the results don't depend on what other builds left in the default cache.

## The DMGs on GitHub

`.github/workflows/macos_arm64.yml` and `macos_x86_64.yml` build the arm64 and x86_64 DMGs on GitHub-hosted runners every Sunday, on demand (`workflow_dispatch`), and on pre-release tags (`v*-alpha*`, `-beta*`, `-rc*`, `-RC*`, as `linux_packages.yml`), and run Natron-Tests on them. Both call `macos_dmg.yml` with their architecture and runners. Weekly and on-demand runs keep the DMG (artifact `Natron-macOS-<arch>-dmg`), its minos list (`-minos`), the build logs (`-build-logs`) and the test results (`Natron-macOS-<arch>-tests`) for 14 days; on a pre-release tag, the DMG and the test results are attached to the GitHub release if the tests pass. On RB-2.6, the weekly and on-demand runs whose tests pass (with Natron-Tests master) also replace the DMG and its test results on the rolling `natron_testing` pre-release (see "The natron_testing pre-release" in `Documentation/source/maintainers/github-builds.rst`).

| | build runner | test runner |
|---|---|---|
| arm64 (`macos_arm64.yml`) | `macos-15` (3 M1 CPUs, 7 GB) | `macos-26` |
| x86_64 (`macos_x86_64.yml`) | `macos-15-intel` (4 CPUs) | `macos-26-intel` |

- **Runners.** The build runner is pinned (`macos-15`, never `macos-latest`) and is at most one macOS release above the deployment target (14.0), with Xcode 16.4 and its macOS 15.5 SDK (`XCODE_APP` in `macos_sdk_definition.sh`): building for the previous macOS release is the well-supported case, while targeting 14.0 from macOS 26 means an SDK, a toolchain and MacPorts binary archives two releases ahead. **When the deployment target moves** (`NATRON_MACOS_RELEASE_MIN`), move the build runners and `XCODE_APP` with it, then rebuild the SDKs with `macos_sdk_build.yml`, mode `scratch`, and commit the pin lines it prints (an update of an SDK keeps the ports built with the old Xcode). The tests may run on a newer macOS (the latest runners); the oldest supported macOS is checked with `natron-test.sh` in a clean macOS 14 VM (GitHub retired its macOS 14 images).
- **SDK.** `provision.sh` runs on the runner (its guard accepts GitHub-hosted runners) with the SDK steps minus `disk`, `nobrew` and `clt` (the runner's Xcode is used). Homebrew is moved away first: `/usr/local` (Intel Homebrew; the compilers search `/usr/local/include` and `/usr/local/lib`) and `/opt/homebrew` (arm64; build systems such as CMake may look there). On macOS 15 MacPorts' binary archives are built for macOS 15, so `BUNDLE_ONLY_REBUILD=1` keeps `buildfromsource ifneeded` and makes `step_rebuild_target` rebuild from source only the ports whose files go into the DMG (`bundled_ports`: the libraries, Qt, Python and PySide2 ports, and the ports owning what they link, recursively, and the ports owning a file of the same name, which the DMG's licence step lists too), not the build tools (LLVM, Rust, GCC, CMake...). The overlay ports have no archives and are built from source anyway.
- **Stages.** From scratch this takes longer than GitHub's 6-hour job limit, so `macos_sdk.yml` runs as up to 4 chained jobs (2 from scratch on Intel): each one runs `provision.sh` for at most `BUDGET_MINUTES`, stops it, and saves the whole state (`/opt/local` with MacPorts' build directories, `/opt/osmesa`, `/opt/llvm`, the done markers) as an artifact that the next job restores; MacPorts resumes the interrupted build. The job that finishes saves the SDK as the artifacts `natron-sdk-macos-<arch>-<key>-<YYYYMMDD>-<run>` (for the builds, without MacPorts' port archives) and `…-full` (with them, to update it), kept 90 days, where the key is a hash of what defines the SDK, and only that: `tools/MacPorts` (not its `skills`), `provision.sh`, `check-minos.sh`, `macos-release.sh`, `omp-probe.cpp` and `macos_sdk_definition.sh` (the list of SDK steps and the Xcode); not the `Portfile.orig` and `Portfile.patch` files, which only track upstream. The Natron build is not part of it: `provision.sh`'s `build` step runs `build-dmg.sh`.
- **Bounds.** An update that isn't finished after `UPDATE_MAX_STAGES` stages (2, `macos_sdk.yml`) fails: it has then taken as long as a rebuild from scratch on Intel (raise it if that needs more stages). MacPorts' `rev-upgrade` doesn't run by itself and only reports (`revupgrade_autorun no`, `revupgrade_mode report`, set by `step_macports_conf`, in the tart image too): left to itself, it runs after every install and upgrade and rebuilds from source the ports whose files link a missing library, after each port that `step_rebuild_target` rebuilds. `step_rebuild_target` runs it before its rebuilds: it rebuilds every broken port from source, once, with the others: those of the DMG, and the build tools (with `BUNDLE_ONLY_REBUILD=1`, `provision.sh update` upgrades only the outdated ports of the DMG, so a build tool left at its installed version may link a library that changed); after its rebuilds, any broken port fails it. The failure lists the ports (`~/provision-logs/broken-ports.txt`) in the run's error. The way out is in `Documentation/source/maintainers/github-builds.rst`, "Recovering the macOS SDK".
- **Pinned SDK.** Only `macos_sdk_build.yml` builds or updates the SDKs (mode `update`, from the pinned SDK, or `scratch`), and then builds a DMG and runs Natron-Tests with them; `tools/sdk-pins.txt` pins the SDK of each architecture (its id and SHA-256), and the DMG workflows and the macOS CI only download and restore that SDK, so they never install or upgrade a port. A build whose SDK definition (the key above) changed since the pinned SDK fails until the SDK is rebuilt and pinned in the same pull request. A Linux job finds the SDK (on the `macos-sdk` release, or as an artifact of the run that built it), so it holds no macOS runner. See "The macOS SDK" in `Documentation/source/maintainers/github-builds.rst`.
- **DMG.** `provision.sh fixups build` (`build-dmg.sh`; no `sync`: the SDK's overlay is this commit's), as `natron-build.sh`, with this commit: `launchBuildMain.sh` builds Natron and the plug-ins with CMake for macOS 14.0, makes the DMG with `build-OSX-installer.sh` (ad-hoc signed, as in the tart VM), and checks it with `check-minos.sh -t 14.0`, which must pass on every Mach-O file in the DMG, and with `check-system-libs.sh`: every non-weak `/usr/lib` or `/System` library that it loads must be in `macos14-system-libs.txt`, the list of the arm64 DMG that passed Natron-Tests on a clean macOS 14 (#2047), and no rpath or library load may be a relative path (#2142). Add a library to the list only after checking that macOS 14 has it (`natron-test.sh`).
- **minos exceptions.** Static libraries that are not shipped are not checked by the DMG check, only by `step_rebuild_target`, which lists the ports still built for a newer macOS after a rebuild in `~/provision-logs/rebuild_target.skip` (in the build logs; the SDK stage that finishes also lists them as a warning in the run summary). The known one is `librsvg`: its `librsvg-2.a` has the Rust standard library objects of MacPorts' `rust` binary archive, built for macOS 15; its dylib, which is shipped, has minos 14.0 but links the same objects (ld warns). check-minos can't see that; the clean macOS 14 VM test of #2047 covered it (the SVG reader tests passed). Nor does check-minos see a link to a system library that macOS 14 doesn't have (`check-system-libs.sh` does): the macOS 15.5 SDK has HVF (`/usr/lib/libhvf.dylib`, macOS 15.4 and later), which FreeType's configure enables, so the overlay's `freetype` disables it below a 15.4 target (otherwise `Arena.ofx` links it and doesn't load on macOS 14).
- **Tests.** On a fresh runner of the latest macOS of the architecture, with Homebrew and `/Library/Frameworks/Python.framework` moved away and no `/opt/local`: `macos_dmg_tests.yml` runs `run-natron-tests.sh`, the script that `natron-test.sh` runs in its VM, with the same result files.
- **Limits, compared with the tart builds.** The SDK and the DMG are built with Xcode 16.4's macOS 15.5 SDK (deployment target 14.0), not the Command Line Tools 15.3; the Xcode version (`macos_sdk.sh`) and the `osmesa-install` commit (`NATRON_OSMESA_INSTALL_COMMIT` in `macos-release.sh`) are part of the SDK key, the runner image's other tools and the MacPorts archives are not. The GitHub tests run on macOS 26, not 14, and the runner keeps Xcode, so problems that only show on macOS 14 or without the Command Line Tools are only caught by `natron-test.sh`, run by hand on the DMGs of each beta, rc and final release (and for #2047); `check-minos.sh` and `check-system-libs.sh` catch the two known kinds (a too-new minos, a too-new system library) in every run. A release tag run makes a release build of the tag, with the plug-ins at their `Natron-x.y.z` tags (`launchBuildMain.sh`, #2051), as the Linux and Windows workflows do.
- **On macOS 14.** To check a GitHub-built DMG on the oldest supported macOS, download it (`gh run download <run id> -n Natron-macOS-arm64-dmg`, or the release asset) and run `natron-test.sh` on it (see [Test a DMG on a bare macOS 14](#test-a-dmg-on-a-bare-macos-14)): the DMGs of each beta, rc and final release (done for #2047).

## Test a DMG built elsewhere on GitHub's latest macOS

`macos_arm64.yml` with the `dmg` input builds nothing: it runs the same tests (`macos_dmg_tests.yml`) on a DMG built elsewhere, e.g. with `natron-build.sh`, on a clean `macos-26` runner, the latest macOS arm64 that GitHub offers: it downloads the DMG, mounts it, copies `Natron.app` out of it as a user would, moves Homebrew (`/opt/homebrew` and `/usr/local`) and `/Library/Frameworks/Python.framework` away (there is no MacPorts), and runs the whole Natron-Tests suite with its known failures. This checks that the macOS 14 build runs on the newest macOS. The DMG has to be uploaded first:

- **Pre-release (`v*-alpha*`, `-beta*`, `-rc*`, `-RC*`).** If a tart DMG replaces the GitHub-built one, delete the GitHub-built DMG and its test results from the release of the tag first (the names differ: a tart DMG has its own date and commit), attach the tart DMG, then run the tests on it:

  ```sh
  gh release view v2.6.0-rc1 --json assets --jq '.assets[].name'        # the GitHub-built *-arm64* assets
  gh release delete-asset v2.6.0-rc1 Natron-…-macOS14-arm64.dmg          # and its -tests* files
  gh release upload v2.6.0-rc1 natron-builds/<vm>/natron_github_RB2/1/Natron-*-macOS14-arm64.dmg
  gh workflow run macos_arm64.yml -f dmg=v2.6.0-rc1
  ```

  With `dmg=TAG`, the workflow takes the release's only `*-arm64.dmg` asset (`dmg=TAG/ASSET` for a given one), and when the tests pass on an arm64 DMG it attaches `<dmg name>-tests.txt`, `-tests-summary.txt` and `-unit_tests_failures.zip` to the release (`-f attach=false` to only test). An on-demand run uses the workflow and `run-natron-tests.sh` of the branch it runs on (RB-2.6 by default), and Natron-Tests master, not those of the tag.
- **Not `natron_testing`.** Only the DMGs built on GitHub go to the `natron_testing` pre-release (see above): a run with `dmg` never publishes there, so don't upload a tart DMG to it.
- **Any other build.** Upload it to a draft release, which only the repository's maintainers can see, and give the draft's tag and the asset name (the workflow's download job has `contents: write`, which it needs to see drafts); nothing is attached to a draft:

  ```sh
  gh release create macos-dmg-tests --draft --title "macOS DMGs to test (draft, never published)" --notes "" || true
  gh release upload macos-dmg-tests --clobber Natron-….dmg
  gh workflow run macos_arm64.yml -f dmg=macos-dmg-tests/Natron-….dmg
  ```

  The DMG can also be a workflow run artifact (`dmg=RUN_ID/ARTIFACT`) or the `https://` URL of a `.dmg` file.

The results are kept as the artifact `Natron-macOS-arm64-tests` (14 days): `gh run download <run id> -n Natron-macOS-arm64-tests`. An x86_64 DMG given to `macos_arm64.yml` runs under Rosetta, as a smoke test of the workflow only; `run-natron-tests.sh` takes the known failures of the app's architecture (`KNOWN_FAILURES_ARCH`), not the runner's.

## Settings

Environment variables (see `tart-common.sh`): `BASE_IMAGE` (default `NATRON_MACOS_BASE_IMAGE` in `tools/jenkins/macos-release.sh`, pinned by digest for reproducible release images; `BASE_IMAGE=ghcr.io/cirruslabs/macos-sonoma-base:latest` tries the newest one), `TEST_BASE_IMAGE` (the vanilla image of `natron-test.sh`, pinned by digest in `tart-common.sh`), `SDK_IMAGE`, `VM_CPU` (8), `VM_MEMORY` (16384 MB), `VM_DISK` (250 GB), `TART_KEY` (`~/.ssh/natron-tart_ed25519`), `OSMESA_INSTALL_SRC`, `NATRON_TESTS_SRC`, `NATRON_TESTS_URL`, `NATRON_TESTS_REF` (natron-test.sh), `TEST_TIMEOUT` (14400 s, natron-test.sh), `GUEST_PROXY_ALLOW` (`*:80 *:443`), and `RSYNC`. `MACPORTS_VERSION` and the Python version (`pyver`, 3.11) are at the top of `provision.sh`; the macOS target (14.0), the Command Line Tools version (15.3) and the base image are in `tools/jenkins/macos-release.sh`. On an SDK image made with an older Python, `natron-sdk.sh update` installs the new Python ports and switches `openimageio`'s python variant (`step_python_migrate`). Runtime files (address cache, VM logs) go to `$TMPDIR/natron-tart` (`TART_RUN`); SSH control sockets go to `/tmp/natron-tart-$UID` (`TART_SOCK`), because macOS's `$TMPDIR` path is too long for a Unix socket. Only one `natron-sdk.sh`, `natron-build.sh` or `natron-test.sh` runs at a time (lock in that directory).

## Networking

The scripts don't rely on the VM getting an IPv4 address. On hosts with corporate network filters (seen on a macOS 27 host with Cisco Secure Client, CrowdStrike and endpoint filters), the guest gets no DHCP lease and the NAT forwards nothing, even though the vmnet bridge and IPv6 work. So:

- `softwareupdate` ignores `ALL_PROXY`: `provision.sh`'s `clt` step sets the system SOCKS proxy (`networksetup`, on every network service) for the install of the Command Line Tools, and turns it off afterwards (and in the `fixups` step).
- the guest is reached at its IPv4 address when it gets one within a minute, otherwise at its IPv6 link-local address on the vmnet bridge, which is found with `tart exec` (the cirruslabs guest agent) or, for an image without the agent (the vanilla image of `natron-test.sh`, `VM_AGENT=0`), among the guests that answer a `ping6` to the bridge's all-nodes address (`ff02::1`): the one whose `en0` has the VM's MAC address (`tart get`), read over ssh (the guest isn't in the host's `ndp` table). The scripts check that ssh really reaches the expected VM (a token written with `tart exec`, or the guest's MAC address without the agent).
- internet access goes through a reverse SOCKS proxy carried by the SSH connection (`ssh -R 127.0.0.1:1080 -o PermitRemoteOpen='*:80 *:443' admin@<address>`; by hand, see section 0 of `INSTALL_MACOS.md`), listening on the guest's loopback only. `provision.sh` passes it as `ALL_PROXY=socks5h://127.0.0.1:1080` to curl, git, MacPorts (`sudo env ALL_PROXY=…`) and osmesa-install. pip can't use SOCKS proxies, so the build step runs `privoxy` on the guest's loopback (HTTP → SOCKS) for it, and QtPy is fetched with curl and installed offline.
- MacPorts syncs its ports tree from `https://distfiles.macports.org/ports.tar.gz` (`port sync`) instead of rsync, which can't use a SOCKS proxy. MacPorts itself is installed and upgraded from the official `.pkg` (`MACPORTS_VERSION` in `provision.sh`).

## Security notes

- The VMs use tart's default shared (NAT) network: they can only be reached from the host, not from the LAN. Don't attach them to a bridged network.
- The SOCKS proxy opens no port on the host, but whatever runs in the guest (port builds, pip, build scripts) can reach, through the host, anything the host can reach on the allowed ports: the internet, but also services on the host's loopback and the intranet or VPN. `GUEST_PROXY_ALLOW` (passed to ssh's `PermitRemoteOpen`) limits the destinations to ports 80 and 443 by default.
- The cirruslabs images have the well-known `admin`/`admin` account with passwordless sudo, and they log in automatically. The scripts use the password once to install a dedicated SSH key, then log in with the key. The account and its password are still in the SDK image.
- Downloads are verified: the MacPorts `.pkg` (checksum and Developer ID signature of the MacPorts release manager), the QtPy wheel (pinned sha256), and the G'MIC sources (sha256 pinned in openfx-gmic's sources: its `Makefile` today, `gmic_sources.txt` after openfx-gmic#263; checked by its CMake build, which `build-plugins.sh` uses).
- Only files tracked by git under `tools/` are copied from the Natron checkout, and the copies are removed from the image at the end of `create`/`update`. `push` publishes the image, including the default credentials above: check the registry's visibility first.
