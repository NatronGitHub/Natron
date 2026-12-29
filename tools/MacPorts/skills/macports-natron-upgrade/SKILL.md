---
name: macports-natron-upgrade
description: Upgrade the local Natron MacPorts portfile overlay against upstream MacPorts, and build Natron into a macOS arm64 DMG. Use when asked to update/upgrade the Natron MacPorts ports, run check.sh, reintegrate upstream Portfile changes, resolve failing Natron patchfiles after a MacPorts sync, regenerate Portfile.patch files, or build Natron / produce a DMG via tools/jenkins/launchBuildMain.sh. Enforces that pinned ports (those with a PINNED file: libraw, librsvg, opencolorio, openimageio, freetype, sox, py-numpy) keep their Portfile.
version: 1.0.0
tags: [skill, macports, natron, portfile, upgrade]
---

# MacPorts (Natron) Upgrade

## Overview
This skill drives the upgrade of Natron's local MacPorts portfile overlay (`tools/MacPorts/`) against upstream MacPorts: refresh upstream, detect diverged ports with `check.sh`, reintegrate upstream changes onto Natron's customizations, rebuild installed ports, fix failing patchfiles, and regenerate every `Portfile.patch`.

## Usage
Use this skill when the user asks to:
- "upgrade the local MacPorts for Natron" / "update the Natron ports"
- run `check.sh` and fix obsolete Portfiles
- reintegrate upstream MacPorts changes after `sudo port selfupdate`
- fix a Natron patchfile that no longer applies after a MacPorts sync
- regenerate `Portfile.patch` files (unified diffs of `Portfile.orig` → `Portfile`)
- build Natron and produce a macOS (arm64) `.dmg` via `tools/jenkins/launchBuildMain.sh`

## Core Concepts

Each port dir under `tools/MacPorts/<category>/<port>/` follows this convention:
- `Portfile` — the effective portfile MacPorts uses (upstream + Natron customizations).
- `Portfile.orig` — snapshot of the **upstream** MacPorts Portfile it was last synced from. This is the marker `check.sh` compares against.
- `Portfile.patch` — `diff -u Portfile.orig Portfile`, i.e. Natron's customizations as a unified diff.
- `files/` — patchfiles referenced by the Portfile.

Key tooling in `tools/MacPorts/` (run from that dir):
- `./check.sh [--all]` — for every installed overlay port (every overlay port with `--all`), compares `Portfile.orig` (or the `Portfile` itself when there is no `.orig`) and `files/*` against the freshly-synced upstream tree, by content. Prints each obsolete port plus the suggested reintegration command, `files/*` that are missing, differ from upstream, or are unused (not referenced by the Portfile and not shipped upstream), port directories without a `Portfile`, and whether `/opt/MacPorts-Natron` differs from the tree (then re-run `./sync.sh`). Exit status 1 when something needs action. Read-only.
- `./sync.sh` — `rsync`s the whole repo into the overlay `/opt/MacPorts-Natron` and runs `portindex`.
- `./clean.sh` — removes `work/` build dirs and editor backups.

Layout facts:
- Overlay MacPorts reads: `/opt/MacPorts-Natron` (declared first in `/opt/local/etc/macports/sources.conf`).
- Upstream ports tree (what `check.sh` diffs against): the tree of the `[default]` source in `sources.conf`, i.e. `/opt/local/var/macports/sources/rsync.macports.org/macports/release/tarballs/ports` (rsync) or `/opt/local/var/macports/sources/distfiles.macports.org/ports` (https) — `check.sh` locates it as `$ports`.

## libomp is no longer pinned

From 2021 to 2026-11-15, `lang/libomp` was pinned to 11.1.0. Both upstream bugs behind the pin are fixed: the foreign-thread crash was fixed in 13.0.0 and the Debug-only exit crash in 18.1.0 (see `lang/libomp/README.md` and https://github.com/devernay/libomp-repro). The overlay no longer has a `lang/libomp/Portfile`, so MacPorts uses the upstream port and `check.sh` ignores libomp. The old pinned Portfile is kept as `lang/libomp/Portfile~20261115` (MacPorts ignores it), with its `files/patch-libomp11-*.diff` and `files/reviews.llvm.org_D88252.diff`.

## Pinned ports

These overlay ports (each has a `PINNED` file: `ahead` of upstream, unpin when upstream's version is >= ours; or `older`, held back) are deliberately at another version than upstream, or carry patches that must survive reintegration. On reintegration, update only `Portfile.orig` (and regenerate `Portfile.patch`); keep the effective `Portfile` unless the user explicitly approves a version change. Each pinned port has a `PINNED` file: line 1 is the kind, `ahead` (newer than upstream: unpin as soon as upstream catches up, which `check.sh` reports as "upstream caught up: unpin") or `older` (held back until the reason is gone); line 2 is the reason. `check.sh` prints only the `Portfile.orig` update for pinned ports:

| port | pinned | why |
|---|---|---|
| `graphics/libraw` | 0.22.3 + `patch-libraw-0.22.3-gpl-demosaic-packs.diff` | upstream LibRaw dropped the GPL demosaic packs in 0.19; the patch restores them (`+gpl2`: AHD-Mod, AFD, VCD, Mixed, LMMSE; `+gpl3`: AMaZE; Natron installs both). When bumping the version, check that the patch still applies and that `make check` (tests/demosaic_test) reports the packs; rev-bump openimageio so it rebuilds against the same libraw |
| `graphics/opencolorio` | 2.6.0 (ahead of upstream 2.5.1) | VFX Reference Platform CY2027; keep it until upstream reaches 2.6, and rev-bump openimageio when the OCIO minor version changes |
| `graphics/openimageio` | 3.2.3.0 (ahead of upstream 3.1.17.0) + `oiio-3.2.3-jpeg2000-miplevels.patch`, `oiio-3.2.3-jpeg2000-small-write.patch`, `oiio-3.2.3-jpeg2000-jph-output.patch`, `oiio-3.2.3-oiiotool-croptofull-miplevels.patch`, `oiio-3.2.3-jpeg-ioproxy-reopen.patch`, `oiio-3.2.3-jpeg-reducedresolutions.patch`, `oiio-3.2.3-raw-reducedresolutions.patch` | the latest OpenImageIO release, with the JPEG 2000 resolutions and the JPEG 1/2, 1/4 and 1/8 scales and the half-size RAW image read as MIP levels on request (open hint `oiio:ReducedResolutions`), JPEG 2000 images under 32 pixels, `.jph` (JPH) files, greyscale HTJ2K and 32-bit or float input written correctly (and HTJ2K errors reported, not aborting), oiiotool keeping MIP levels when it crops to the display window, and the JPEG reader keeping the caller's IOProxy when it reopens a file (when bumping the version, check that the patches still apply); unpin when upstream reaches 3.2.3.0, keeping the Natron patches. The 3.1 → 3.2 install-name change needs openfx-io rebuilt |
| `print/freetype` | 2.15.0_2 (ahead of upstream 2.15.0_0) + patches | no HVF when `macosx_deployment_target` is older than 15.4 (`Arena.ofx` failed to load on macOS 14), and a backport of FreeType's unreleased fix 05f343a (reflected text near 45°/135°/225°/315° came out unrotated in openfx-arena's Text); unpin when MacPorts ships a FreeType release that contains 05f343a (2.15.1 or later), after checking that it does: `check.sh` only compares version and revision |
| `graphics/librsvg` | 2.63.5 (ahead of upstream 2.58.5) + patch | the 2.58 series has no fix for CVE-2026-96889; built with meson and cargo-c as upstream's `librsvg-devel`, without AVIF; unpin when upstream reaches 2.63.5 or a later release with the fix |
| `audio/sox` | 14.9.0.1, sox_ng (ahead of upstream SoX 14.4.2) | sox_ng, the maintained fork, installed with the SoX names for openfx-arena's AudioCurve; unpin when upstream sox moves to sox_ng 14.9.0.1 or later |
| `python/py-numpy` | 2.4.6 (older than upstream 2.5.5) | VFX Reference Platform CY2027 (NumPy 2.4); unpin when the platform year of the branch's next release allows upstream's version |

MacPorts never downgrades: if a pinned port was installed in a newer version, `sudo port -f uninstall <port>` and install it again with the same variants.

## Compiler pin (clang)

Natron's release builds use Apple clang with MacPorts' `libomp` (`tools/jenkins/compiler-common.sh`, #1134); when Apple clang can't build the C++ standard with `libomp` (or with `NATRON_MACOS_CLANG=macports`) it auto-selects a MacPorts `clang-mp-*`. The right version depends on the macOS version — **verify, don't assume older notes**:

- **Legacy:** older macOS pinned `clang_version=16` (`11` on 10.6) for two reasons — clang-17/18 once mis-linked `-fopenmp` against `@rpath/libc++.1.dylib`, and clang-19+ emits `__kmpc_dispatch_deinit`, which was absent from the then-pinned libomp 11.1.0.
- **Current (macOS 26 / Darwin 25 — verified):** both reasons are resolved. `clang++-mp-17 -stdlib=libc++ -fopenmp` links against `/usr/lib/libc++.1.dylib` correctly (no `@rpath`), and libomp is no longer pinned (upstream libomp has `__kmpc_dispatch_deinit`). `compiler-common.sh` therefore picks the **newest installed** `clang-mp-*` capped at the MacPorts default for the OS (≤22 on Darwin ≥25, ≤18 on Darwin 24, ≤17 otherwise, so macOS 10.15 behaves as before); clang-16 need not be forced.
- **Verify on the running OS before trusting a pin:**
  ```bash
  printf 'int main(){}\n' > /tmp/t.cpp
  clang++-mp-17 -stdlib=libc++ -fopenmp /tmp/t.cpp -o /tmp/t && otool -L /tmp/t | grep -E 'libc\+\+|libomp'
  ```
  Expect `/usr/lib/libc++.1.dylib` and `/opt/local/lib/libomp/libomp.dylib`. If a future clang regresses the libc++ path, pin a known-good `clang-mp-N` by editing the `compiler-common.sh` selection chain.
- MacPorts' *port-build* default clang is separate: derived in `clang_compilers.tcl` from `${os.major}` + `${compiler.cxx_standard}` (Darwin≥25 → clang-22). That builds the dependency ports; the Natron app build uses `compiler-common.sh`'s choice.
- `clang_dependency` PortGroup excludes all `macports-clang-*` (`compiler.blacklist`), forcing those ports (e.g. upstream's `libomp` and `curl`, which the overlay no longer has) onto the system Apple clang.

## Privilege note
`sudo port ...` cannot be run by the agent. For every `sudo` step you **MUST** print the exact command, ask the user to run it, and wait for them to confirm/paste output before continuing.

## Workflow

```mermaid
graph TD
    A[selfupdate: sudo] --> B[./check.sh]
    B --> C[Reintegrate upstream per port<br/>keep pinned Portfiles]
    C --> D{check.sh clean?}
    D -- no --> C
    D -- yes --> E[./sync.sh]
    E --> F[upgrade outdated: sudo,<br/>redirect to log]
    F --> G{build/patch<br/>failures?}
    G -- yes --> H[fix patchfiles/Portfiles] --> E
    G -- no --> I[regen all Portfile.patch]
```

### Step 0 — Preconditions
Confirm the working directory is the MacPorts repo root (it contains `check.sh`, `sync.sh`, and category dirs like `lang/`, `graphics/`). All commands below run from there unless noted.

### Step 1 — Refresh MacPorts + upstream ports tree (sudo)
Ask the user to run:
```bash
sudo port selfupdate
```
This updates MacPorts base and syncs the upstream ports tree that `check.sh` diffs against.

### Step 2 — Detect diverged ports
```bash
./check.sh
```
For each diverged port it prints `<path>: stale, reintegrate: ...` (pinned: `<path>: upstream changed: refresh Portfile.orig ...`) and a suggested `cp ...; patch < Portfile.patch` command, plus any `files/*` that are missing, differ from upstream, or are unused. The rules against upstream are those of `../check_overlays.py`, which `check.sh` runs with `--macports-tree`. Use `./check.sh --all` to include ports that aren't installed.

### Step 3 — Reintegrate upstream changes (fix everything)
`Portfile.orig` always becomes the upstream version. For **each** obsolete port (`$P` = the port dir, `$ports` = upstream tree from `check.sh`):
```bash
cp "$ports/$P/Portfile" "$P/Portfile.orig"   # baseline := new upstream (ALL ports)
cp "$ports/$P/Portfile" "$P/Portfile"        # start from new upstream
( cd "$P" && patch Portfile < Portfile.patch )   # re-apply Natron customizations
```
- Naming `Portfile` as the patch target is deterministic (avoids patch guessing between `Portfile.orig`/`Portfile`).
- If hunks reject (`.rej` files), open each `.rej`, merge the change into `Portfile` by hand to fit the new upstream context, then delete the `.rej` (and any `.orig` left by `patch`).
- Copy any `files/*` that `check.sh` reported as missing or differing from upstream, and `git rm` the ones it reports as unused.

**Pinned-port exception:** for the pinned ports above, do the first line only (`cp upstream → Portfile.orig`); **skip** the second `cp` and the re-patch so the pinned `Portfile` is preserved.

Re-run `./check.sh` and repeat Step 3 until it reports nothing obsolete.

### Step 4 — Publish to the overlay
```bash
./sync.sh
```
Fix any `portindex` parse errors it reports (these are Tcl errors in a `Portfile`, e.g. a stray token like `+patchfiles-append`). Re-run `./sync.sh` until `portindex` parses all ports.

### Step 5 — Upgrade installed ports (sudo, capture output)
Ask the user to run and share the log. Prefer the **per-port loop** so one failing port does not stop the rest (best for the fix-and-loop in Step 6):
```bash
sudo -v; for p in $(port -q echo outdated | awk '{print $1}'); do echo "===== upgrading $p ====="; sudo port -v upgrade "$p"; done 2>&1 | tee /tmp/natron-port-upgrade.log
```
- `port -q echo outdated` lists just the outdated port names; `awk '{print $1}'` strips version columns.
- `sudo -v` primes the credential cache so the loop does not re-prompt; no `set -e`, so failures are logged and skipped.

Single-pass alternative (MacPorts handles dependency order, but stops at the first hard failure):
```bash
sudo port -v upgrade outdated 2>&1 | tee /tmp/natron-port-upgrade.log
```

### Step 6 — Fix remaining issues, then loop
Read `/tmp/natron-port-upgrade.log`. For each failure:
- **Patch phase failure** (`N out of M hunks failed`): the Natron patchfile no longer matches the new upstream source. Inspect the per-port build log at `/opt/local/var/macports/logs/<mangled-path>/<port>/main.log` and the extracted source under `/opt/local/var/macports/build/`, then fix the patchfile's context to match the new source (see references note below).
- **Configure/build failure**: address the root cause in the `Portfile` or a `files/*` patch.
- After fixing: `./sync.sh`, ask the user to `sudo port clean <port>`, then re-run Step 5.

Loop Steps 5–6 until `sudo port -v upgrade outdated` completes with no failures.

### Step 7 — Regenerate all Portfile.patch
Rewrite every `Portfile.patch` as the unified diff of its `Portfile.orig` → `Portfile`:
```bash
skills/macports-natron-upgrade/scripts/regen-portfile-patches.sh .
```
This is safe for pinned ports: it only rewrites `Portfile.patch`, never `Portfile`. Review `git status`/`git diff`, then commit per-package (each port dir is its own change) if the user asks.

## Fixing a failing patchfile
The failure is almost always a **context mismatch**: the patch was written for a different source version than the Portfile pins/fetches.
1. Read the port's `main.log` to see which patchfile and hunk failed.
2. Compare the patch's context lines against the actual file in the extracted `work/` source.
3. Edit the patchfile so its context (and `@@` ranges) match the real source, preserving the intent of the `+`/`-` changes.
4. Verify without touching the install prefix:
   ```bash
   cp <extracted-source-file> /tmp/t/<relpath> && ( cd /tmp/t && patch -t -N -p0 < <patchfile> )
   ```
   Expect exit 0 and no `.rej`.

## Building Natron (produce a DMG)

The full macOS build (Natron + OpenFX plugins, bundled into a `.dmg`) is driven by `tools/jenkins/launchBuildMain.sh`, which runs 6 steps: (1) checkout sources, (2) build plugins, (3) build Natron, (4) build installer/DMG, (5) unit tests, (6) archive/cleanup.

**Prerequisites** (installed into `/opt/local` via MacPorts — sudo; see the MacPorts section of `INSTALL_MACOS.md`):
- Full SDK: qt5, python311, **py311-pyside2** (provides the shiboken2 generator), openimageio, ffmpeg, cairo, librsvg, boost, openexr, seexpr/seexpr211, ImageMagick7 +natron, etc.
- **OSMesa** at `/opt/osmesa` (or `$SDK_HOME/osmesa`), built separately via `osmesa-install.sh`.
- Symlinks the build checks (else it hard-exits): `…/site-packages/shiboken2_generator/shiboken2-<PYVER>` **must resolve to a real file**, `/opt/local/bin/shiboken2 → shiboken2-<PYVER>`, and `${SDK_HOME}/Library/lib → Frameworks`.
- The `/opt/MacPorts-Natron` overlay declared in `sources.conf` (this skill's upgrade workflow).

**Launch** (RB-2.6, release; runs **without sudo** — builds into `$WORKSPACE`; long-running, so background it):
```bash
cd tools/jenkins
nohup env NOUPDATE=1 WORKSPACE=$HOME/Development/workspace \
  NATRON_LICENSE=GPL \
  GIT_URL=https://github.com/NatronGitHub/Natron.git GIT_BRANCH=RB-2.6 \
  UNIT_TESTS=false BUILD_NAME=natron_github_RB2 BUILD_NUMBER=1 \
  COMPILE_TYPE=release MKJOBS=8 \
  ./launchBuildMain.sh > /tmp/natron-build.log 2>&1 &
```
`set -e` means it stops at the first error; the log tail shows the failing step. Monitor with `tail -f /tmp/natron-build.log`.

- **arch:** on Apple Silicon it targets arm64 natively (no flag needed; `BITS=Universal` is for older/Intel setups).
- **compiler:** auto-selected by `compiler-common.sh` (Apple clang + `libomp`; for the fallbacks, the newest installed `clang-mp-*`, clang-22 on macOS 26+ — see Compiler pin).
- **output DMG:** under `$WORKSPACE/builds_archive/$BUILD_NAME/$BUILD_NUMBER/` (`build-OSX-installer.sh` writes `<INSTALLER_BASENAME>.dmg`).
- **partial runs:** `BUILD_FROM`/`BUILD_TO` restrict which of the 6 steps run; `DEBUG_SCRIPTS=1` keeps prior binaries to resume.
- **release build:** set `RELEASE_TAG=x.y.z NATRON_DEV_STATUS=STABLE NATRON_BUILD_NUMBER=1` instead of a branch CI build.

**Common prerequisite failure:** `Error: broken MacPort install … shiboken2` means `py311-pyside2` isn't installed (or its generator symlink dangles) → `sudo port -v -N install py311-pyside2`, then ensure the two shiboken symlinks above resolve to real files.

## Quick reference
| Action | Command |
|---|---|
| Refresh upstream (sudo) | `sudo port selfupdate` |
| Detect diverged ports | `./check.sh` |
| Reintegrate one port | `cp $ports/$P/Portfile $P/Portfile.orig; cp $ports/$P/Portfile $P/Portfile; (cd $P && patch Portfile < Portfile.patch)` |
| Publish to overlay | `./sync.sh` |
| Upgrade installed, per-port (sudo) | `sudo -v; for p in $(port -q echo outdated \| awk '{print $1}'); do echo "== $p =="; sudo port -v upgrade "$p"; done 2>&1 \| tee /tmp/natron-port-upgrade.log` |
| Upgrade installed, single pass (sudo) | `sudo port -v upgrade outdated 2>&1 \| tee /tmp/natron-port-upgrade.log` |
| Clean one port (sudo) | `sudo port clean <port>` |
| Regenerate all patches | `skills/macports-natron-upgrade/scripts/regen-portfile-patches.sh .` |
| Per-port build log | `/opt/local/var/macports/logs/<mangled-path>/<port>/main.log` |

## Common mistakes
- **Upgrading a pinned Portfile.** Never bump a pinned port's *version* (change `version`/`checksums`/sources) without explicit user approval. Syntax/compatibility edits required by a MacPorts change are allowed. Its `Portfile.orig` still tracks upstream and its `Portfile.patch` is regenerated normally.
- **Running sudo yourself.** The agent cannot sudo — always hand sudo commands to the user.
- **Leaving `.rej`/`.orig` litter.** After resolving rejects, delete leftover `*.rej` and `patch`-created `*.orig` files before regenerating `Portfile.patch`.
- **Regenerating patches before reintegration.** Do Step 7 last, after `Portfile`/`Portfile.orig` are settled, or the diffs will be wrong.
