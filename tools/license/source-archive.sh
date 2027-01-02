#!/bin/bash
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

# The corresponding source of Natron's packages, on SourceForge (#2366). The packages bundle GPL,
# LGPL, MPL 2.0 and CeCILL-C code, whose licences require its source to be available to whoever
# gets the binaries. The binaries are on GitHub and their source on SourceForge, with a
# SOURCES.txt next to the binaries that says where. That is what GPL-3.0 section 6(d) allows
# ("a different server ... provided you maintain clear directions next to the object code"),
# and the packages are conveyed under GPL-3.0: every GPL-2.0 component may be (it is "or
# later", "version 2 or 3", or has another licence), and so may LGPL-2.1 code, "or later" or not
# (LGPL-2.1 section 3: mpg123 and Cairo are LGPL-2.1 only, and components/README.md says that
# these binaries convey them under GPL-3.0; LibRaw's LGPL-2.1 code is GPL-3.0 in the GPL builds).
# GPL-2.0 section 3 and LGPL-2.1 section 4 alone would need the source "from the same place",
# so a GPL-2.0-only or LGPL-2.1-only library never comes in without its source next to the
# binaries (sdk-source-mirror.rst).
#
# Layout on SourceForge (https://sourceforge.net/projects/natron/files/Third_Party/Sources/):
#   Third_Party/Sources/<file>              the Linux SDK's upstream tarballs (sdk-source-mirror.rst)
#   Third_Party/Sources/MacPorts/<port>/<file>   the distfiles of the ports bundled on macOS
#   Third_Party/Sources/MSYS2/<file>        the MSYS2 source packages of the packages bundled on Windows
#   Third_Party/Sources/MSYS2-natron/<pkgbase>/<file>  the upstream sources of Natron's MSYS2 packages
#   Third_Party/Sources/git/<name>-<commit>.tar.xz     the sources that are git commits
#   Third_Party/Sources/Natron-<commit>/    one folder per Natron commit that has packages:
#       Natron-<commit>-src.tar.xz          Natron with its submodules and build scripts
#       Natron-<commit>-sources-<platform>.tar.xz  each package's SOURCES.txt, its manifest and,
#                                           on macOS, the Portfile and files/ of every bundled port
#       SOURCES-MANIFEST-<platform>.txt     the manifest, with the sha256 of every file above
#   (<platform>: linux-<arch>, macos-<arch>, windows-<arch> for the packages, with collect's
#   optional -<label> after <arch> for a second bundle of one architecture; an SDK's,
#   <platform>-sdk-<arch>, and linux-qt6-sdk-<arch> or macos-qt6-sdk-<arch> for the qt6 SDKs,
#   so that the two SDKs of one commit don't share a name)
#   Third_Party/Sources/<repo>-<commit>/    the same, for the bundles that a plug-in repository
#                                           (openfx-io, ...) publishes itself (collect -i)
# The upstream files are shared by all the commits; a file name is never given another content.
#
# The files of the packages (the weekly, on-demand and release packages of RB-2.6, from the
# first weekly after this copy began: not the SDK archives, whose source is on SourceForge only)
# are also on GitHub, as release assets of NatronGitHub/Natron, which CI uploads with the
# packages (publish; SourceForge is the second copy, which the maintainer uploads). A plug-in
# repository's bundles (collect -i) have their folder <repo>-<commit> on the release
# natron-sources of that repository (publish -R, or GITHUB_REPOSITORY in its CI), uploaded by its
# own jobs with its GITHUB_TOKEN, never on another repository's (the folder's <repo> is the
# repository's name), and no upstream file: those are on Natron's mirrors, which have the upstream
# files of Natron's SDK and of G'MIC, CImg and pocketfft (plugin_upstream, which Natron's packages
# list), or, for a Linux distribution's source packages and the zlib and libpng archives, at their
# URLs (its SOURCES.txt says so). The
# natron-sources-upstream-<N> releases that a plug-in
# repository has from before (openfx-misc's natron-sources-upstream-1) are never touched by this
# script: their deletion is the maintainer's, once no published bundle points to them:
#   the files of Natron-<commit>/ on the release natron-sources (pruned with the weekly packages),
#       or, for the packages of a release tag vX.Y.Z..., on the release sources-vX.Y.Z...
#       (GH_SOURCES_OF_TAG, a pre-release that the maintainer creates when tagging, never pruned;
#       the release vX.Y.Z... has no source archive), as
#       Natron-<commit>-src.tar.xz,
#       Natron-<commit>-sources-<platform>.tar.xz and Natron-<commit>-SOURCES-MANIFEST-<platform>.txt
#       (<id>/<id>-<rest> is the asset <id>-<rest>, <id>/<file> the asset <id>-<file>);
#   every other file on the releases natron-sources-upstream-<N> (1, 2, ...: a new one when the
#       newest has GH_MAX_ASSETS assets, below GitHub's 1000 per release), never deleted, as the
#       asset named after its path, every byte other than A-Z a-z 0-9 . _ - written +XX (its hex
#       code): MacPorts/x264/x264-1.tar.bz2 is MacPorts+2Fx264+2Fx264-1.tar.bz2.
# GitHub takes files under 2 GiB: a larger one is refused (none is above 700 MB today).
# Only the assets in state "uploaded" count: an upload cut short leaves an incomplete asset,
# which upload deletes and sends again.
#
# Commands:
#   source-archive.sh collect [-S] [-P PREV_SOURCES] [-N] -p linux|macos|windows -a ARCH[-LABEL]
#                             -n NATRON_SRC [-c COMMIT] [-i ID] [-K SDK_SOURCES] -o DIR -s SOURCES_TXT
#                             [-g GITDIR]... [-f FILES]... [-l PORT_OR_PACKAGE]...
#                             [-M OSMESA_DIR[:LLVM_DIR]] [-x ERE]... [BUNDLED_DIR]...
#       Run by the package builds (build-*-installer.sh), CI and local: writes DIR/
#       SOURCES-MANIFEST.txt, the list of the sources of what the package bundles (on macOS, also
#       DIR/macports/<port>/ with its Portfile and files/), and SOURCES_TXT, which points to the
#       folder of this commit. Linux: every source of the SDK (build-Linux-sdk.sh SOURCES_LIST);
#       macOS and Windows: the MacPorts ports and MSYS2 packages that own the bundled binaries of
#       the BUNDLED_DIRs (macOS: also the ports trees' revisions and the PortGroups that the
#       Portfiles use). -g: a git checkout bundled too (the plug-ins), recorded at its commit.
#       -c: the commit of NATRON_SRC, when it is not a git checkout (the copy of tools/ in the
#       tart VM, natron-sdk.sh).
#       -a: the architecture (Linux: x86_64 or aarch64), with an optional -LABEL (letters, digits,
#       ".", "_" and "-") for a second bundle of the same commit and architecture: the
#       manifest's platform is <platform>-ARCH-LABEL (linux-x86_64-ubuntu24), which stage needs
#       (one DIR per platform); the SDK and its sources are ARCH's.
#       -i: a plug-in repository's own bundle (openfx-io, ...): ID is <repo>-<commit> of the
#       plug-in checkout, the folder of its sources, and Natron's tree (NATRON_SRC, whose scripts
#       list the SDK's sources and build its libraries) is recorded as a git source at its commit;
#       SOURCE_ARCHIVE_VERSION, if set, is the bundle's version in its SOURCES.txt. -K: the
#       bundled libraries come from the SDK archive whose "collect -S" output (its
#       <archive>.sources.tar.xz, extracted) is SDK_SOURCES, a Linux SDK of the same
#       architecture: its list replaces the one at NATRON_SRC's commit, which could be another
#       SDK's, and Natron's tree is also recorded at the SDK's commit. With -i, Linux needs -K or
#       -N (macOS and Windows map the bundled libraries to the ports and packages of the SDK).
#       With -i, SOURCES.txt points to Natron's mirrors for the upstream files, which a plug-in
#       repository doesn't copy, and each -f file must be, by its path and sha256, one of
#       plugin_upstream, of NATRON_SRC's osmesa.sh pins, or of the Linux SDK's sources at
#       NATRON_SRC, of SDK_FLAVOUR's flavour (default qt5; if NATRON_SRC has
#       tools/jenkins/sdk-common.sh and tools/jenkins/include/scripts/), or have only URLs of
#       plugin_urls (a Linux distribution's, zlib's, libpng's; no "." or ".." segment): else
#       collect fails. Add it to plugin_upstream, whose files every Natron
#       package lists, so that Natron's mirrors have them. No network.
#       -f: more upstream sources (a tarball that a plug-in build downloads, such as G'MIC's),
#       "<name><TAB><sha256><TAB><urls>[<TAB><size>]" lines (extra_files).
#       -l (macOS and Windows, without -S or -N): a port or package that a bundled binary links
#       statically, which no bundled file belongs to (ImageMagick7 for openfx-arena's Arena.ofx;
#       natron_imagemagick and osmesa on Windows): it is listed with its sources as the owners of
#       the bundled files are, and collect fails if it isn't installed (macOS: active). A Windows
#       package is named in full, or without MINGW_PACKAGE_PREFIX (natron_imagemagick).
#       -M (macOS and Windows): OSMesa and its LLVM, built by osmesa-install and linked statically
#       (openfx-misc's Shadertoy), installed in OSMESA_DIR and LLVM_DIR (default OSMESA_DIR/../llvm:
#       macOS /opt/osmesa and /opt/llvm, Windows ${MINGW_PREFIX}/osmesa and llvm). They are not
#       MacPorts ports, and the Windows osmesa package is osmesa-install's prebuilt archive: their
#       sources are those of the Linux SDK (tools/jenkins/include/scripts/pkg/osmesa.sh), the Mesa,
#       GLU and LLVM tarballs, and osmesa-install at the commit that built them
#       (OSMESA_DIR/osmesa-install-commit, written by the macOS SDK's provision.sh; on Windows, the
#       osmesa PKGBUILD's _commit, if the osmesa package installed is that PKGBUILD's version; else
#       osmesa.sh's), and collect fails if OSMESA_DIR and
#       LLVM_DIR have other Mesa and LLVM versions than osmesa.sh. With -S -p windows (the package
#       repository zip, nothing installed), the osmesa package's sources are listed that way
#       without -M, at its PKGBUILD's _commit, checked against the Mesa and LLVM versions of its
#       PKGBUILD.
#       Windows: Natron's own packages (tools/MINGW-packages) are listed with the sources of
#       NATRON_SRC's PKGBUILDs; a package of one of their pkgbases that MSYS2's CI built (its
#       packager, MSYS2_PACKAGER_ERE) has MSYS2's source package; another one at another version
#       than the PKGBUILD's fails: install the package repository of the NATRON_SRC checkout.
#       -N: a bundle not built with Natron's SDK (MSVC, a distribution's packages): no SDK, port
#       or package is listed, and every bundled library is unmapped unless -x matches it.
#       A bundled library or framework binary that no port or package owns (not under the
#       prefix, or under it without an owner: a pip module, a file of a removed package) is an
#       "unmapped" line, which stage refuses, unless it is Natron's own (Natron*, libNatron*) or
#       its name matches an ERE of -x: a library under a licence that needs no source, from
#       elsewhere (a "nosource" line). Linux maps nothing: a library bundled from outside the SDK
#       is not detected (today they are all under permissive licences).
#       -S: the sources of an SDK archive instead (platform <platform>-sdk): Linux, the same; macOS,
#       every active port (run it where the SDK was provisioned); Windows, every package of
#       tools/MINGW-packages (the package repository zip; runs anywhere). SDK_FLAVOUR (qt5, the
#       default, or qt6) names the Linux and macOS SDK: qt6's platform is <platform>-qt6-sdk
#       (Windows has one package repository for both). -K accepts either flavour's SDK.
#       -P (macOS, no -N): the "collect -S" output (extracted) of an SDK whose ports are installed.
#       With -S, the SDK that this one was updated from; without -S (a package or a plug-in
#       bundle), the SDK it is built with (its <id>.sources.tar.xz on the macos-sdk release, or
#       the sdk-sources of its artifact), whose platform must be macos-sdk-ARCH or
#       macos-qt6-sdk-ARCH, and which the manifest names in an "sdk" line. An SDK update keeps
#       some ports (the build tools) at their installed version, whose Portfile the ports tree
#       may no longer have, and a package maps a bundled file to every port that has a file of
#       its name (sdk_usage_macos.py --owners): such a port's Portfile, files/, PortGroups and
#       distfiles are taken from PREV_SOURCES when it lists the same version and variants (else
#       collect fails, as without -P). A port at its ports tree's version is taken from the tree,
#       as without -P.
#   source-archive.sh stage -n GIT -o STAGEDIR [-u SF_USER] [-L LISTING] DIR...
#       Run by the maintainer, after a release, a weekly or an SDK is published, on the DIRs of
#       the published packages (their docs/sources, or Contents/Resources/sources on macOS), all
#       of one commit, one DIR per platform (it refuses two DIRs of the same platform, which would
#       write the same files: collect each bundle with its own -a ARCH-LABEL). It downloads every
#       upstream file that the mirror doesn't have yet (from its own URLs, else the mirror),
#       checks its sha256 (a URL that serves other bytes than the pinned file is skipped for the
#       next one, e.g. an archive that its server builds on the fly), archives the git sources (or
#       takes SourceForge's archive of one that can't be cloned) and the commit with its submodules
#       (GIT: a clone of Natron, or of the plug-in repository of an -i ID, that has the commit),
#       checks that every file is below SourceForge's 10 GB limit, and prints the rsync commands
#       that upload STAGEDIR (with rsync 3, not openrsync: see upload_rsync). It uploads nothing.
#       LISTING: the mirror's listing, "<size> <path>" lines (else read, read-only, with sftp as
#       SF_USER: mirror_listing). A file of the mirror is the file of its name, unless the
#       manifest gives its size (MacPorts) and the mirror's copy has another: a distfile replaced
#       upstream under the same name (a "stealth update"), whose new content goes to
#       <dir>/sha256-<sha256>/<name> (resolve_dest).
#       A plug-in repository's bundles (an -i ID) stage their folder <repo>-<commit>/ only, on
#       SourceForge as on GitHub: no upstream file or git archive.
#   source-archive.sh check [-u SF_USER] [-L LISTING] DIR...
#       After the upload: fails if a file of the manifests is not on the mirror (or has another
#       size than the manifest gives). For a plug-in repository's bundle (an -i ID): its folder,
#       and the upstream files that Natron's mirrors keep for it (mirrored_files: not its git
#       sources, nor the files of plugin_urls, which are at their URLs).
#   source-archive.sh staged DIR...
#       Read-only, over HTTPS, without an account (linux_sdk.yml's plan job, before it builds an SDK
#       image, on the "collect -S" output of the commit): fails unless the mirror has, for each
#       DIR, the <id>/SOURCES-MANIFEST-<platform>.txt that stage wrote, and that it lists every
#       source of DIR's manifest (a file by its sha256, or by its name if DIR doesn't pin it; a
#       git source by its name and commit). The folder <id>/ is uploaded after the upstream files
#       (stage's rsync commands), so it says that the whole source was uploaded; check, after the
#       upload, checks every file. For a plug-in repository's bundle (an -i ID; its sources job,
#       right after collect): fails unless SourceForge has each upstream file that Natron's
#       mirrors keep for it (as check; a HEAD request each), and says whether its folder is
#       there yet, which doesn't fail (the plug-in repository's publish and stage upload it).
#   source-archive.sh prune [-u SF_USER] [-L LISTING] PUBLISHED_COMMIT...
#       Prints the sftp commands that delete the Natron-<commit> and <repo>-<commit> folders whose
#       commit has no package left on GitHub (PUBLISHED_COMMIT: the commits, or their 7-character
#       prefixes, of every published release, natron_testing and natron-weekly package and SDK,
#       of the plug-in repositories' bundles, and of the packages on SourceForge:
#       sdk-source-mirror.rst lists the read-only commands). It
#       deletes nothing, never prints a published commit's folder, and never deletes an
#       upstream file: they are shared by the commits and the SDK, and their clean-up is the
#       approved list of sdk-source-mirror.rst, which must keep every file that a kept
#       manifest lists.
#   source-archive.sh stage -G [-q] [-R REPO] [-t TAG] -n GIT -o STAGEDIR DIR...
#       The same, for the copy on GitHub (gh, read-only): what the GitHub releases lack
#       (TAG: the release tag vX.Y.Z... of the packages, whose folder goes to the release
#       sources-vX.Y.Z...; natron-sources without -t). The sha256 of an unpinned file that
#       GitHub has is its asset's digest. -q: no "Upload it with" line, for a caller that
#       uploads the tree itself (publish).
#   source-archive.sh upload [-R REPO] [-t TAG] TREE
#       Upload every file of TREE (a Third_Party/Sources tree of stage) that the GitHub releases
#       don't have yet, never replacing an asset: a package's folder to natron-sources, or to
#       sources-TAG with -t TAG, the other files to the newest natron-sources-upstream-<N> with
#       room (created as pre-releases if missing, except sources-TAG, which must exist:
#       create-sources-release; a full upstream release, one that GitHub refuses at 1000 assets,
#       passes to the next; it refuses to take a folder's release past GH_MAX_ASSETS). Then it checks
#       the size and the sha256 digest of every asset it uploaded itself against the file of
#       TREE (an asset that another job uploaded meanwhile is left as it is). It needs gh with contents: write (GH_TOKEN,
#       GH_REPO). It paces its uploads (SOURCE_ARCHIVE_GH_PACE seconds before each, 8: below
#       GitHub's 500 content-creating requests an hour), and retries a request that GitHub
#       refuses for its rate limits or fails on a server or network error, after 1, 5, 15 and
#       60 minutes (SOURCE_ARCHIVE_GH_RETRY). Also the one-shot upload of a tree staged by hand.
#   source-archive.sh publish [-R REPO] [-t TAG] -n GIT DIR...
#       stage -G, upload and check -G: run by CI, on the DIRs of the packages that it is about
#       to publish (all of one commit), GIT a URL of Natron's repository, or of the plug-in
#       repository whose bundles they are (collect -i), REPO. For a plug-in repository, only the
#       folder <repo>-<commit> goes to its natron-sources, no upstream file.
#   source-archive.sh check -G [-R REPO] [-t TAG] DIR...
#       check, on GitHub: every file of the manifests, the git archives and the folder's files
#       included, is a complete asset; its size and sha256 are those that the manifest gives,
#       if it gives them (a pinned file of another content than GitHub's of that name goes to
#       its sha256-<sha256>/ path, as on SourceForge). A plug-in repository's bundle: its folder
#       on REPO's releases, the upstream files on the natron-sources-upstream-<N> of
#       NatronGitHub/Natron (read-only), or else on SourceForge (a warning names each one: a
#       HEAD request, as staged); a file on neither mirror fails.
#   source-archive.sh prune -G [-R REPO] [-d DAYS] PUBLISHED_COMMIT...
#       Delete, on GitHub, the package folders of natron-sources whose newest asset was
#       uploaded more than DAYS (30) days ago and whose commit is not published. Never an
#       upstream file, nor the folders of a release tag (-t TAG fails). A plug-in repository's
#       job runs it on its own releases, with the commits that published prints (and neither
#       touches the natron-sources-upstream-<N> releases that it has from before, as
#       openfx-misc: they are deleted by hand, on the maintainer's approval). Every job runs
#       it only after a successful publication (its last step, under set -e, or a job of its
#       own with if: ${{ !cancelled() && needs.<publish>.result == 'success' }}), with -d 30
#       and the published commits plus its own commit (openfx-misc, for its per-push folders:
#       -d 0 with explicit keep lists, the published commits, the uploads of the last 2 days,
#       and the weekly and release folders of the last 30 days). A published list that can't
#       be read or is empty fails the job (::error::) and nothing is pruned; a failed prune
#       fails it too ("The plug-in repositories' bundles" in
#       Documentation/source/maintainers/sdk-source-mirror.rst).
#   source-archive.sh published [-R REPO]
#       Read-only (gh): prints the commits of the bundles that a plug-in repository publishes,
#       one per line: the commit in each <build>.SOURCES.txt of its releases, in the name of each
#       dated asset (<YYYYMMDD>-<sha>), and that of each published release's tag (not the
#       releases of the sources). Fails on any error (never a short list for prune). Run it in
#       its own command, never in a process substitution, whose status is lost. `published`
#       warns about release assets that have no SOURCES.txt (bundles made before their source
#       was collected); those warnings are expected.
#   -R REPO (OWNER/NAME): the repository whose releases hold the copy on GitHub; else GH_REPO,
#       else GITHUB_REPOSITORY (CI), else gh's default (the checkout's).
#   source-archive.sh sources-release TAG
#       Prints the release of the packages' folders of the release tag TAG (vX.Y.Z...):
#       sources-TAG (attach_to_prerelease.sh, for the release notes).
#   source-archive.sh create-sources-release TAG
#       Run by the maintainer when tagging, with gh logged in as a maintainer (GH_REPO): creates
#       sources-TAG, a pre-release (never the latest release), its tag at the commit of TAG.
#       CI never creates it (its GITHUB_TOKEN can't put a tag at an older commit once a workflow
#       file has changed since): publish -t, upload -t, stage -G -t and check -G -t fail at once
#       when it is missing.
# Tested by source-archive_test.sh.

set -euo pipefail
export LC_ALL=C

SF_HOST=frs.sourceforge.net
SF_DIR=/home/frs/project/natron/Third_Party/Sources
# (tests: a file:// URL)
SF_DOWNLOAD=${SOURCE_ARCHIVE_SF_DOWNLOAD:-https://downloads.sourceforge.net/project/natron/Third_Party/Sources}
SF_FILES=https://sourceforge.net/projects/natron/files/Third_Party/Sources
# SourceForge: "Individual files larger than 10 GB will not replicate out to our mirrors and can
# not be downloaded" (Release Files for Download)
MAX_SIZE=${SOURCE_ARCHIVE_MAX_SIZE:-10000000000}
# the prefixes of MacPorts and MSYS2 (tests: a made-up tree)
MACPORTS_PREFIX=${SOURCE_ARCHIVE_MACPORTS_PREFIX:-/opt/local}
# the owners of a macOS package's files (collect -p macos; a sparse checkout needs it too)
SDK_USAGE_MACOS=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../utils/sdk_usage_macos.py
PACMAN_DB=${SOURCE_ARCHIVE_PACMAN_DB:-/var/lib/pacman/local}
MSYS2_SOURCES=https://repo.msys2.org/mingw/sources
# the packager of MSYS2's packages (%PACKAGER% in pacman's database): its CI, "CI
# (https://github.com/msys2/msys2-autobuild/actions/runs/<run>/job/<job>)", before 2026-05 "CI
# (msys2/msys2-autobuild/<commit>/<run>)"; Natron's packages are built without PACKAGER
MSYS2_PACKAGER_ERE=${SOURCE_ARCHIVE_MSYS2_PACKAGER_ERE:-'^CI [(](https://github[.]com/)?msys2/'}
# the copy on GitHub: "Up to 1000 release assets may be associated with a single release", "Each
# file included in a release must be under 2 GiB" (GitHub, About releases); gh reads GH_REPO
GH_FILES=https://github.com/NatronGitHub/Natron/releases
GH_SOURCES="natron-sources"
# (the notes of a plug-in repository's releases of the sources: Natron's maintainer guide)
GH_DOC=https://natron.readthedocs.io/en/rb-2.6/maintainers/sdk-source-mirror.html
GH_UPSTREAM="natron-sources-upstream"
# the release of the packages' folders of a release tag (-t vX.Y.Z...), {tag} its tag: a pre-release
# of its own (the tag's release has no source archive), made by create-sources-release, never
# pruned. Never a name that starts with "v": the
# workflows that run on tags ('v*', 'v*-rc*', ...: release builds and packages), the release feed
# and the scripts that read release tags would take it for a Natron release (sdk-source-mirror.rst)
GH_SOURCES_OF_TAG='sources-{tag}'
# (set by -t: the release tag whose packages' folders go to GH_SOURCES_OF_TAG)
GH_RELEASE_TAG=""
GH_MAX_ASSETS=${SOURCE_ARCHIVE_GH_MAX_ASSETS:-900}
GH_MAX_BYTES=${SOURCE_ARCHIVE_GH_MAX_BYTES:-$((2 * 1024 * 1024 * 1024))}
# (tests: a smaller limit)
GH_RELEASE_LIMIT=${SOURCE_ARCHIVE_GH_RELEASE_LIMIT:-1000}
# the seconds before each upload, and between the attempts of a request that GitHub refuses
# for its rate limits ("80 content-generating requests per minute and no more than 500 ... per
# hour", and GITHUB_TOKEN's 1,000 requests per hour per repository, Rate limits for the REST
# API) or fails on a server or network error; the last wait, an hour, outlasts a rate-limit
# window
GH_PACE=${SOURCE_ARCHIVE_GH_PACE:-8}
GH_RETRY=${SOURCE_ARCHIVE_GH_RETRY:-60 300 900 3600}
# an incomplete asset younger than GH_STALE seconds may be another job's upload in progress: it is
# read again after each wait of GH_WAIT (30 minutes in all), and deleted only once it is older
GH_STALE=${SOURCE_ARCHIVE_GH_STALE:-1800}
GH_WAIT=${SOURCE_ARCHIVE_GH_WAIT:-60 120 240 480 900}
# the releases that exist (gh_listing, gh_ensure)
GH_SEEN=" "
# the repository of the copy on GitHub (gh reads GH_REPO): in CI, the repository of the workflow
if [ -z "${GH_REPO:-}" ] && [ -n "${GITHUB_REPOSITORY:-}" ]; then export GH_REPO=$GITHUB_REPOSITORY; fi

die() { echo "Error: $*" >&2; exit 1; }
# set_repo REPO: -R REPO, the repository of the copy on GitHub
set_repo() {
    [[ "$1" =~ ^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$ ]] || die "-R $1: not OWNER/NAME"
    export GH_REPO=$1
}
# gh_name: the name of the repository of the copy on GitHub (Natron if GH_REPO is unset)
gh_name() { local r=${GH_REPO:-NatronGitHub/Natron}; echo "${r##*/}"; }
# check_repo ID: the folder ID (<name>-<commit>) goes to the releases of its own repository, the
# one named <name>, never to another's (without -R, GH_REPO or GITHUB_REPOSITORY, only Natron's:
# gh would take the checkout's repository, whatever it is)
check_repo() {
    [ "${1%-*}" = "$(gh_name)" ] ||
        die "the sources of $1 go to the releases of the repository ${1%-*}, not of ${GH_REPO:-NatronGitHub/Natron (no -R, GH_REPO or GITHUB_REPOSITORY)}: give -R <owner>/${1%-*}"
}
# release_tag TAG: -t TAG, a release tag (vX.Y.Z...); sets GH_RELEASE_TAG
release_tag() {
    case $1 in v[0-9]*) GH_RELEASE_TAG=$1 ;; *) die "-t $1: not a release tag (vX.Y.Z...)" ;; esac
}
# sources_of_tag TAG: the release of the packages' folders of the release tag TAG
sources_of_tag() { echo "${GH_SOURCES_OF_TAG//\{tag\}/$1}"; }
sha256() { if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | awk '{ print $1 }'; }
filesize() { wc -c < "$1" | tr -d ' '; }
tab() { local IFS=$'\t'; echo "$*"; }

# is_library PATH: a shared library or a framework binary (X.framework/Versions/V/X), the files
# that must have an owner
is_library() {
    local fw
    case "$1" in
        *.dylib|*.so|*.so.*) return 0 ;;
        *.framework/Versions/*/*)
            fw=${1%.framework/Versions/*}
            [ "${1##*/}" = "${fw##*/}" ] && return 0 ;;
    esac
    # (Windows file names are not case-sensitive: FOO.DLL)
    case "$(tr '[:upper:]' '[:lower:]' <<< "${1##*/}")" in
        *.dll|*.pyd) return 0 ;;
    esac
    return 1
}

# unmapped OWNED: the "unmapped" lines of the libraries of OWNED (map_owned) that no package owns,
# except Natron's own (Natron*, libNatron*) and those of NOSOURCE_RE (-x), which are "nosource"
# lines
unmapped() {
    awk -F'\t' '$1 != "-" { ok[$2] = 1 } { all[$2] = 1 } END { for (f in all) if (!ok[f]) print f }' "$1" | sort |
        while IFS= read -r f; do
            is_library "$f" || continue
            case "${f##*/}" in Natron*|libNatron*) continue ;; esac
            if [ -n "$NOSOURCE_RE" ] && grep -q -E "$NOSOURCE_RE" <<< "${f##*/}"; then
                tab nosource "$f"
            else
                tab unmapped "$f"
            fi
        done
}

# map_owned INDEX BUNDLED OWNERS_FUNCTION (Windows): "owner<TAB>bundled" of every bundled file of
# BUNDLED (one per line) and every file of INDEX ("basename<TAB>path") of the same basename, the
# owner ("-": none, or no such file in INDEX) given by OWNERS_FUNCTION, which reads paths (one per
# line) and prints "path<TAB>owner" for those that have one (pacman_owners). One join and one
# owner query for the whole package (one per bundled file would take minutes). macOS gets the same
# lines from the MacPorts registry (sdk_usage_macos.py --owners).
map_owned() {
    local work
    work=$(mktemp -d)
    # "path<TAB>bundled", "-<TAB>bundled" if no file of INDEX has its basename
    awk -F'\t' 'NR == FNR { if ($1 in p) p[$1] = p[$1] SUBSEP $2; else p[$1] = $2; next }
        { n = $0; sub(/.*\//, "", n)
          if (n in p) { k = split(p[n], a, SUBSEP); for (i = 1; i <= k; i++) print a[i] "\t" $0 } else print "-\t" $0 }' \
        "$1" "$2" > "$work/map"
    awk -F'\t' '$1 != "-" { print $1 }' "$work/map" | sort -u | "$3" > "$work/owners"
    awk -F'\t' 'NR == FNR { o[$1] = $2; next } { print (($1 in o) ? o[$1] : "-") "\t" $2 }' "$work/owners" "$work/map"
    rm -rf "$work"
}

# bundled_binaries DIR...: the shared libraries and executables of the DIRs, one per line
bundled_binaries() {
    find "$@" -type f \( -name '*.dylib' -o -name '*.so' -o -name '*.so.*' -o -iname '*.dll' -o -iname '*.pyd' -o -iname '*.exe' -o -perm -u+x \) \
        ! -name '*.py' ! -name '*.sh' ! -name '*.txt' 2> /dev/null | sort -u
}

# pacman_owners: "path<TAB>owner" of the paths of stdin (one per line) that a package owns, in
# batches ("<path> is owned by <package> <version>"; a path without an owner gets an error, which
# the awk skips). (macOS: sdk_usage_macos.py --owners, which reads the MacPorts registry.)
pacman_owners() {
    tr '\n' '\0' | xargs -0 pacman -Qo 2> /dev/null |
        awk '{ i = index($0, " is owned by ") } i { split(substr($0, i + 13), a, " "); print substr($0, 1, i - 1) "\t" a[1] }' || true
}

# test_build FILE WHAT COMMIT NOR OTHERS: append to FILE the paragraph about a WHAT (package,
# archive) that nobody published, a test build whose source is its commit (NOR: other published
# copies, "\nnor ..."; OTHERS: what the manifest lists besides the commit)
test_build() {
    cat >> "$1" <<EOF
If this $2 is not an asset of a release of NatronGitHub/Natron
($GH_FILES)$4,
for example a workflow artifact of a run that published nothing, it is a
test build, not distributed: its source is the commit
$3 of https://github.com/NatronGitHub/Natron,
with its submodules, and the other sources ($5)
that its SOURCES-MANIFEST.txt lists. The rest of this file is about the
published ${2}s.

EOF
}

# folder_files FILE URL ID PLATFORM WHAT LIBS SRC MANIFEST: append to FILE the three files of the
# folder ID at URL (MANIFEST: the name of its manifest there)
folder_files() {
    cat >> "$1" <<EOF

  $2

  $3-src.tar.xz
      $7
  $3-sources-$4.tar.xz
      this file, SOURCES-MANIFEST.txt (the list of every other source of this
      $5, as the build wrote it) and, for macOS, the MacPorts Portfile
      and patches of every $6
  $8
      the same list, with the path on this mirror and the sha256 of every
      file, as the first $5 of this commit for $4 wrote it (if
      your $5 is a later build of the same commit, this list is the
      first build's: use the SOURCES-MANIFEST.txt that comes with your
      $5; every file that it lists is on the mirror too)
EOF
}

# write_sources_txt FILE ID PLATFORM VERSION: the directions to the source of a package or, with -S,
# of an SDK archive or the Windows package repository zip; with -i (an ID that is not Natron's), of
# a plug-in repository's bundle
write_sources_txt() {
    local id="$2" platform="$3" version="$4" what=package libs="bundled library" name="${2%-*}" src
    local scripts="" repo=Natron
    src="Natron at this commit, with its submodules and build scripts (tools/)"
    if [ "$SDK" = 1 ]; then
        what=archive libs=port
        # (the same: an SDK that macos_sdk.yml or build_pacman_repo.yml built and nobody published;
        # the Linux SDK image is published as soon as it is built, its source first)
        cat > "$1" <<EOF
Natron's $platform build SDK, commit ${id##*-}:
where to get the source code

EOF
        test_build "$1" archive "${id##*-}" "
nor the Linux SDK image ghcr.io/natrongithub/natron-sdk-rockylinux9" "the upstream archives"
        cat >> "$1" <<EOF
This archive contains the libraries and tools that Natron and its plug-ins
are built with, under the GNU GPL, the GNU LGPL, the MPL 2.0, the CeCILL-C
and other licences. The complete corresponding source code of everything in
this archive is available, at no charge, from SourceForge (GPL-3.0 section
6(d); the archive is conveyed under GPL-3.0, which all its GPL-2.0 and LGPL
code allows):
EOF
    elif [ "$name" != Natron ]; then
        what=bundle repo=$name
        src="$name at this commit, with its submodules and build scripts"
        # (-N: Natron built none of its libraries)
        if [ "$NOSDK" = 1 ]; then
            scripts=".
The scripts of Natron that it was bundled with are the git source Natron"
        else
            scripts=".
The scripts of Natron that built its libraries and bundled them are the git
source Natron"
        fi
        cat > "$1" <<EOF
$name ${version:-(development build)}, commit ${id##*-}, $platform bundle:
where to get the source code

This bundle contains OFX plug-ins, and code and libraries under the GNU GPL,
the GNU LGPL, the MPL 2.0, the CeCILL and other licences (see the licences in
the bundle). The complete corresponding source code of everything in this
bundle is available, at no charge, from GitHub and from SourceForge, and a
few upstream archives from their projects or distributions (GPL-3.0
section 6(d); the bundle is conveyed under GPL-3.0, which all its GPL-2.0 and
LGPL code allows):
EOF
    else
        # (every package run uploads its packages as workflow artifacts, and only some of those
        # runs publish them: the first paragraph says what an unpublished one is)
        cat > "$1" <<EOF
Natron ${version:-(development build)}, commit ${id##*-}, $platform package:
where to get the source code

EOF
        test_build "$1" package "${id##*-}" "" "the plug-in repositories at their
commits, the upstream archives"
        cat >> "$1" <<EOF
This package contains Natron, OFX plug-ins and libraries under the GNU GPL,
the GNU LGPL, the MPL 2.0, the CeCILL-C and other licences (see the licences
in the package). The complete corresponding source code of everything in this
package is available, at no charge, from SourceForge and from GitHub (GPL-3.0
section 6(d); the package is conveyed under GPL-3.0, which all its GPL-2.0 and
LGPL code allows):
EOF
    fi
    if [ "$what" = bundle ]; then
        # (a plug-in repository's bundle: its own repository's releases first, which its job
        # uploads with the bundle, then SourceForge, the second copy, which the maintainer uploads)
        folder_files "$1" "https://github.com/NatronGitHub/$repo/releases/tag/$GH_SOURCES" "$id" "$platform" "$what" "$libs" "$src" \
            "$id-SOURCES-MANIFEST-$platform.txt"
        cat >> "$1" <<EOF

The same three files are on SourceForge, in

  $SF_FILES/$id/

(the last one named SOURCES-MANIFEST-$platform.txt there).

The other sources that the manifest lists, with their sha256, are not copied
there. A source package of a Linux distribution (Ubuntu, Debian), and an
archive of zlib or libpng, are at the URLs that the manifest gives, and a git
source is in its repository, at the commit given, with its submodules. Every
other upstream archive is on Natron's mirrors, under the path that the
manifest gives, in

  $SF_FILES/

and on the releases $GH_UPSTREAM-1, -2, ... of

  $GH_FILES

named after its path, with every character other than A-Z a-z 0-9 . _ -
written +XX, its hexadecimal code ("/" is +2F: MacPorts/zlib/zlib-1.3.1.tar.xz
is the asset MacPorts+2Fzlib+2Fzlib-1.3.1.tar.xz)$scripts.
EOF
    else
        folder_files "$1" "$SF_FILES/$id/" "$id" "$platform" "$what" "$libs" "$src" "SOURCES-MANIFEST-$platform.txt"
        cat >> "$1" <<EOF

The upstream source archives that it lists are in

  $SF_FILES/

(SOURCES-MANIFEST-$platform.txt gives the path of each one under
Third_Party/Sources$scripts).
EOF
    fi
    # (a package's: CI publishes it on GitHub; an SDK's is on SourceForge only)
    if [ "$what" = package ]; then
        cat >> "$1" <<EOF

The same files are on GitHub, as release assets: the three files above on

  $GH_FILES/tag/$GH_SOURCES

(for a package of a release vX.Y.Z: on the release $(sources_of_tag vX.Y.Z),
$GH_FILES/tag/$(sources_of_tag vX.Y.Z)), named $id-src.tar.xz,
$id-sources-$platform.tar.xz and
$id-SOURCES-MANIFEST-$platform.txt; the upstream source archives on
the releases $GH_UPSTREAM-1, -2, ..., each one named after
its path, with every character other than A-Z a-z 0-9 . _ - written +XX, its
hexadecimal code ("/" is +2F: MacPorts/zlib/zlib-1.3.1.tar.xz is the asset
MacPorts+2Fzlib+2Fzlib-1.3.1.tar.xz).
EOF
    fi
    cat >> "$1" <<EOF

The source code stays available there for as long as this $what is
distributed. Questions: https://github.com/NatronGitHub/$repo/issues
EOF
}

collect_linux() { # collect_linux NATRON_SRC MANIFEST ARCH
    local work path
    work=$(mktemp -d)
    mkdir -p "$work/src"
    # ARCH: the SDK scripts choose some sources by it (pkg/librsvg.sh's cargo-c binary), and
    # sdk-common.sh otherwise takes it from this host's uname -m: list those of -a's architecture.
    # build-Linux-sdk.sh unsets LD_LIBRARY_PATH and then runs the python3 of PATH. In the SDK
    # image, PATH starts with the SDK (/opt/Natron-sdk/bin), whose python3 needs LD_LIBRARY_PATH:
    # list the sources with the PATH of an SDK build, without the SDK's directories
    path=$(tr ':' '\n' <<< "$PATH" | grep -v '^/opt/Natron-' | paste -sd: -)
    (cd "$1/tools/jenkins" && env PATH="$path" ARCH="$3" DOWNLOAD=1 SOURCES_LIST="$work/list.txt" WORKSPACE="$work" \
         bash include/scripts/build-Linux-sdk.sh > "$work/log.txt" 2>&1) ||
        { cat "$work/log.txt" >&2; rm -rf "$work"; die "build-Linux-sdk.sh SOURCES_LIST failed"; }
    [ -s "$work/list.txt" ] || { rm -rf "$work"; die "build-Linux-sdk.sh listed no source"; }
    cat "$work/list.txt" >> "$2"
    rm -rf "$work"
}

# macports_default_tree: the directory of the [default] ports tree of sources.conf, whose
# _resources has the PortGroups (rsync://H/P/ports.tar.gz, or the https:// tarball of
# provision.sh's ports_https_source: var/macports/sources/H/P/ports)
macports_default_tree() {
    local url
    url=$(awk '!/^#/ && /\[default\]/ { print $1; exit }' "$MACPORTS_PREFIX/etc/macports/sources.conf" 2> /dev/null || true)
    case "$url" in
        file://*) echo "${url#file://}" ;;
        rsync://*|https://*|http://*) url=${url#*://}; url=${url%.gz}; echo "$MACPORTS_PREFIX/var/macports/sources/${url%.tar}" ;;
    esac
}

# tree_revision TREE: the revision of a ports tree (.git_commit of the rsync tarballs, or its git
# commit), "-" if unknown
tree_revision() {
    if [ -s "$1/.git_commit" ]; then head -n 1 "$1/.git_commit"
    elif [ -e "$1/.git" ]; then git -C "$1" rev-parse HEAD 2> /dev/null || echo -
    else echo -
    fi
}

# copy_portgroups PORTFILE TREE DEFAULT_TREE OUT: copy the PortGroups that PORTFILE uses, and those
# that they use, from TREE's _resources (else DEFAULT_TREE's) to OUT/_resources/port1.0/group
copy_portgroups() {
    local todo g d f
    todo=$(awk '$1 == "PortGroup" { print $2 "-" $3 ".tcl" }' "$1")
    while [ -n "$todo" ]; do
        g=$(echo "$todo" | head -n 1)
        todo=$(echo "$todo" | sed 1d)
        [ ! -e "$4/_resources/port1.0/group/$g" ] || continue
        for d in "$2" "$3"; do
            f="$d/_resources/port1.0/group/$g"
            if [ -n "$d" ] && [ -f "$f" ]; then
                mkdir -p "$4/_resources/port1.0/group"
                cp -p "$f" "$4/_resources/port1.0/group/"
                todo=$(printf '%s\n%s' "$todo" "$(awk '$1 == "PortGroup" { print $2 "-" $3 ".tcl" }' "$f")" | sed '/^$/d')
                break
            fi
        done
    done
}

# negated_defaults PORT +V1+V2...: " -D" for each default variant D of PORT ("[+]D", or "(+)D" from
# variants.conf) that is not among the installed ones: port distfiles adds the defaults, and
# ImageMagick7 +natron conflicts with its default +x11
negated_defaults() {
    local v
    { port -q variants "$1" 2> /dev/null || true; } | sed -n 's/^ *[[(]+[])]\([^:]*\):.*/\1/p' |
        while read -r v; do
            case "$2+" in
                *"+$v+"*) ;;
                *) printf ' -%s' "$v" ;;
            esac
        done
}

# reuse_port PORT VERSION OUTDIR MANIFEST WORK: copy PORT's Portfile, files/, PortGroups and
# distfiles ("file" lines) from PREV_SOURCES (collect -P) if its manifest lists PORT at VERSION
# (with its variants); fails otherwise
reuse_port() {
    local m="$PREV_SOURCES/SOURCES-MANIFEST.txt"
    [ -n "$PREV_SOURCES" ] && [ -f "$PREV_SOURCES/macports/$1/Portfile" ] || return 1
    # the "file" lines that follow the "port PORT VERSION" line
    awk -F'\t' -v p="$1" -v v="$2" '
        $1 == "port" { on = ($2 == p && $3 == v); if (on) found = 1; next }
        $1 != "file" { on = 0 }
        on { print }
        END { exit !found }' "$m" > "$5/reused" || return 1
    rm -rf "${3:?}/macports/$1"
    mkdir -p "$3/macports"
    cp -pR "$PREV_SOURCES/macports/$1" "$3/macports/"
    # (a PortGroup that a port of the current tree already brought, of the same name and version,
    # is not copied again: the reused port is listed with that one)
    copy_portgroups "$3/macports/$1/Portfile" "$PREV_SOURCES/macports" "" "$3/macports"
    cat "$5/reused" >> "$4"
    # (the earlier SDK's trees, at their revisions then: a tree path may then be listed twice, at
    # the current revision and at the earlier one, which the reused ports come from)
    awk -F'\t' '$1 == "portstree"' "$m" >> "$5/prevtrees"
}

collect_macos() { # collect_macos OUTDIR MANIFEST DIR...
    local out="$1" manifest="$2" work port ver variants dir tree tree_ver inst default name sha urls size
    shift 2
    work=$(mktemp -d)
    if [ "$SDK" = 1 ]; then
        # the SDK archive: every active port
        port -q installed active | awk '{ print $1 }' | sort -u > "$work/ports"
    else
        bundled_binaries "$@" > "$work/bundled"
        # the ports with a file of the name of a bundled one, from the SDK's registry (the same
        # code as the DMG's SDK usage report)
        /usr/bin/python3 -I "$SDK_USAGE_MACOS" --prefix "$MACPORTS_PREFIX" --owners "$work/bundled" \
            --output "$work/owned" || die "sdk_usage_macos.py --owners failed"
        unmapped "$work/owned" >> "$manifest"
        awk -F'\t' '$1 != "-" { print $1 }' "$work/owned" > "$work/ports.all"
        # (and the ports linked statically, -l)
        for port in ${STATIC_OWNERS[@]+"${STATIC_OWNERS[@]}"}; do
            port -q installed "$port" 2> /dev/null | awk -v p="$port" '$1 == p && /\(active\)/ { f = 1 } END { exit !f }' ||
                die "collect -l: the port $port, linked statically, is not installed and active"
            echo "$port" >> "$work/ports.all"
        done
        sort -u "$work/ports.all" > "$work/ports"
    fi
    default=$(macports_default_tree)
    while read -r port; do
        # "  x264 @0.165.3222_0+variant (active)" (a version may have a "-": ImageMagick7's 7.1.2-37)
        ver=$(port -q installed "$port" 2> /dev/null | awk '/\(active\)/ { print $2 }')
        variants=$(echo "$ver" | sed -n 's/^@[^+]*//p')
        variants="${variants//+/ +}$(negated_defaults "$port" "$variants")"
        tab port "$port" "${ver#@}" >> "$manifest"
        inst=${ver#@}
        inst=${inst%%+*}
        # the Portfile of the ports tree gives the distfiles: it must be the installed version's
        # (not so for an outdated port, or an overlay port changed since it was installed); else
        # (-P) the earlier SDK's sources may have it
        if ! dir=$(port dir "$port" 2> /dev/null); then
            reuse_port "$port" "${ver#@}" "$out" "$manifest" "$work" || die "port dir $port failed: no ports tree has it${PREV_SOURCES:+, nor $PREV_SOURCES at ${ver#@}}"
            echo "$port ${ver#@}: no ports tree has it: its Portfile, files/ and distfiles are those of $PREV_SOURCES" >&2
            continue
        fi
        tree_ver=$(port -q info --line --version --revision "$port" 2> /dev/null | tr '\t' _ || true)
        if [ "$tree_ver" != "$inst" ]; then
            reuse_port "$port" "${ver#@}" "$out" "$manifest" "$work" ||
                die "$port $inst is installed, but its Portfile ($dir) is ${tree_ver:-unreadable}${PREV_SOURCES:+, and $PREV_SOURCES does not list $port ${ver#@}}: upgrade or reinstall it, then collect again"
            echo "$port ${ver#@}: the ports tree has ${tree_ver:-no readable Portfile}: its Portfile, files/ and distfiles are those of $PREV_SOURCES" >&2
            continue
        fi
        # (<tree>/<category>/<port>)
        tree=$(dirname "$(dirname "$dir")")
        echo "$tree" >> "$work/trees"
        mkdir -p "$out/macports/$port"
        cp -pR "$dir/Portfile" "$out/macports/$port/"
        if [ -d "$dir/files" ]; then cp -pR "$dir/files" "$out/macports/$port/"; fi
        copy_portgroups "$dir/Portfile" "$tree" "$default" "$out/macports"
        # the sha256 and size of the Portfile's checksums (a failure would lose the port's sources)
        # shellcheck disable=SC2086
        port -q distfiles "$port" $variants > "$work/distfiles" 2> "$work/err" ||
            { cat "$work/err" >&2; die "port distfiles $port $variants failed"; }
        awk -v port="$port" '
            function out() { if (name != "") print name "\t" sha "\t" urls "\t" size }
            /^\[/ { out(); name = substr($1, 2, length($1) - 2); sha = "-"; size = ""; urls = ""; n = 0; next }
            /^ sha256:/ { sha = $2; next }
            /^ size:/ { size = $2; next }
            /^  [a-z]+:\/\// { if (n++ < 2) urls = urls (urls == "" ? "" : " ") $1 }
            END { out() }' "$work/distfiles" |
            while IFS=$'\t' read -r name sha urls size; do
                tab file "MacPorts/$port/$name" "$sha" "$urls" "$size" >> "$manifest"
            done
    done < "$work/ports"
    # the revision of each ports tree, which has the PortGroups and the rest of MacPorts' build
    # scripts
    if [ -s "$work/trees" ]; then
        sort -u "$work/trees" | while IFS= read -r tree; do tab portstree "$tree" "$(tree_revision "$tree")"; done >> "$manifest"
    fi
    # (and those of the earlier SDK, for the ports taken from it)
    if [ -s "$work/prevtrees" ]; then sort -u "$work/prevtrees" >> "$manifest"; fi
    rm -rf "$work"
}

# pkgbuild_sources PKGBUILD: "file<TAB>name<TAB>sha256<TAB>url" or "git<TAB>name<TAB>url<TAB>commit"
# of the remote sources of an MSYS2 PKGBUILD (its local files are in Natron's tree)
# (source and sha256sums: the PKGBUILD's arrays)
# shellcheck disable=SC2154
pkgbuild_sources() {
    (
        # (a PKGBUILD is not written for set -eu)
        set +eu
        # shellcheck disable=SC1090
        MINGW_PACKAGE_PREFIX=${MINGW_PACKAGE_PREFIX:-mingw-w64-ucrt-x86_64} CARCH=${CARCH:-x86_64} source "$1" > /dev/null 2>&1
        local i s name url sum
        for i in "${!source[@]}"; do
            s=${source[$i]}
            sum=${sha256sums[$i]:--}
            if [ "$sum" = SKIP ]; then sum=-; fi
            name=${s%%::*}
            url=${s#*::}
            # (the name of a source without "name::": its URL's, without the #commit= fragment)
            if [ "$name" = "$s" ]; then name=${url%%#*}; name=${name##*/}; fi
            case "$url" in
                git+*) url=${url#git+}; name=${name%.git}
                       tab git "$name" "${url%%#*}" "$(echo "$url" | sed -n -E 's/.*#(commit|tag)=//p')" ;;
                *://*) tab file "$name" "$sum" "$url" ;;
            esac
        done
    )
}

collect_windows() { # collect_windows NATRON_SRC MANIFEST DIR...
    local natron="$1" manifest="$2" work prefix p pkg ver fver base pb env desc want packager from
    shift 2
    work=$(mktemp -d)
    # Natron's own packages (tools/MINGW-packages): their PKGBUILD is in Natron's tree, their
    # upstream sources go to MSYS2-natron/<pkgbase>/. "<pkgbase>-<version><TAB><PKGBUILD>", an
    # epoch written "<epoch>~" as in MSYS2's file names (Windows forbids ":")
    # In an MSYS2 environment, only the packages that it builds (their mingw_arch lists it, as
    # build_natron_package_repo.sh checks: e.g. qt5-base is CLANGARM64's only)
    env=$(echo "${MSYSTEM:-}" | tr '[:upper:]' '[:lower:]')
    for p in "$natron"/tools/MINGW-packages/*/PKGBUILD; do
        [ -f "$p" ] || continue
        # shellcheck disable=SC1090,SC2154
        (set +eu; MINGW_PACKAGE_PREFIX=${MINGW_PACKAGE_PREFIX:-mingw-w64-ucrt-x86_64} source "$p" > /dev/null 2>&1
         if [ -n "$env" ] && [[ " ${mingw_arch[*]} " != *" $env "* ]]; then exit 0; fi
         tab "${pkgbase:-${pkgname[0]:-}}-${epoch:+$epoch~}${pkgver:-}-${pkgrel:-}" "$p") || true
    done > "$work/natron-pkgbuilds"
    if [ "$SDK" = 1 ]; then
        # the package repository zip: Natron's packages
        cut -f1 "$work/natron-pkgbuilds" | sort -u > "$work/bases"
    else
    prefix=${MINGW_PREFIX:?run in an MSYS2 shell}
    # (also the private prefixes of Natron's packages, e.g. ${MINGW_PREFIX}/ffmpeg-gpl2/bin)
    find "$prefix" -type f \( -iname '*.dll' -o -iname '*.exe' -o -iname '*.pyd' \) 2> /dev/null |
        awk -F/ '{ print $NF "\t" $0 }' | sort -u > "$work/index"
    bundled_binaries "$@" > "$work/bundled"
    map_owned "$work/index" "$work/bundled" pacman_owners > "$work/owned"
    unmapped "$work/owned" >> "$manifest"
    awk -F'\t' '$1 != "-" { print $1 }' "$work/owned" > "$work/pkgs.all"
    # (and the packages linked statically, -l)
    for pkg in ${STATIC_OWNERS[@]+"${STATIC_OWNERS[@]}"}; do
        if pacman -Q "$pkg" > /dev/null 2>&1; then
            echo "$pkg"
        elif [ -n "${MINGW_PACKAGE_PREFIX:-}" ] && pacman -Q "$MINGW_PACKAGE_PREFIX-$pkg" > /dev/null 2>&1; then
            echo "$MINGW_PACKAGE_PREFIX-$pkg"
        else
            die "collect -l: the package $pkg${MINGW_PACKAGE_PREFIX:+ ($MINGW_PACKAGE_PREFIX-$pkg)}, linked statically, is not installed"
        fi
    done >> "$work/pkgs.all"
    sort -u "$work/pkgs.all" > "$work/pkgs"
    while read -r pkg; do
        ver=$(pacman -Q "$pkg" | awk '{ print $2 }')
        # (an epoch: "1:2.3-1" for pacman, "1~2.3-1" in the file names)
        fver=${ver/:/\~}
        desc=$(cat "$PACMAN_DB/$pkg-$ver/desc" "$PACMAN_DB/$pkg-$fver/desc" 2> /dev/null || true)
        base=$(echo "$desc" | awk '/^%BASE%$/ { getline; print; exit }')
        base=${base:-$pkg}
        # a package of one of Natron's pkgbases is MSYS2's own if MSYS2's CI built it, whose
        # source package is right (even at the version of the -n checkout's PKGBUILD); else it
        # is Natron's, and must be the version of that PKGBUILD: a Natron build of another
        # checkout has sources this checkout doesn't have (MSYS2's source package of that
        # version, if there is one, is the unpatched source)
        from=''
        want=$(awk -F'\t' -v b="$base-" 'index($1, b) == 1 { r = substr($1, length(b) + 1); if (r ~ /^[^-]+-[^-]+$/) { print r; exit } }' "$work/natron-pkgbuilds")
        if [ -n "$want" ]; then
            packager=$(echo "$desc" | awk '/^%PACKAGER%$/ { getline; print; exit }')
            if [[ "$packager" =~ $MSYS2_PACKAGER_ERE ]]; then
                from=msys2
            elif [ "$want" != "$fver" ]; then
                die "$pkg $ver (packager: ${packager:-none}) is not MSYS2's, and $natron/tools/MINGW-packages builds $base $want: give -n the Natron checkout that the package was built from"
            fi
        fi
        tab package "$pkg" "$ver" "$base" >> "$manifest"
        # ("<pkgbase>-<version>[<TAB>msys2]")
        if [ -n "$from" ]; then tab "$base-$fver" "$from"; else echo "$base-$fver"; fi
    done < "$work/pkgs" | sort -u > "$work/bases"
    fi
    while IFS=$'\t' read -r pb from; do
        base=${pb%-*-*}
        # (the same pkgbase and version, unless MSYS2 built it: Natron's freetype has MSYS2's
        # pkgbase)
        p=''
        [ "$from" = msys2 ] || p=$(awk -F'\t' -v b="$pb" '$1 == b { print $2; exit }' "$work/natron-pkgbuilds")
        if [ -n "$p" ]; then
            pkgbuild_sources "$p" | while IFS=$'\t' read -r kind name a b; do
                if [ "$kind" = file ]; then tab file "MSYS2-natron/$base/$name" "$a" "$b"; else tab git "$name" "$a" "$b"; fi
            done >> "$manifest"
        else
            tab file "MSYS2/$pb.src.tar.zst" - "$MSYS2_SOURCES/$pb.src.tar.zst" >> "$manifest"
        fi
    done < "$work/bases"
    # the package repository zip (-S): Natron's osmesa package is osmesa-install's prebuilt archive,
    # so also the sources that it was built from, those of osmesa.sh (with -M for a package), checked
    # against the versions of its PKGBUILD, as nothing is installed
    if [ "$SDK" = 1 ]; then
        p=$(awk -F'\t' '$1 ~ /^mingw-w64-osmesa-install-/ { print $2; exit }' "$work/natron-pkgbuilds")
        if [ -n "$p" ]; then
            c=$(osmesa_pkgbuild_var "$p" _commit)
            [ -n "$c" ] || die "collect -S: no _commit in $p"
            osmesa_pinned_sources "$natron" "$(osmesa_pkgbuild_var "$p" _osmesa)" "$(osmesa_pkgbuild_var "$p" _llvm)" "$c" "$p" >> "$manifest"
        fi
    fi
    rm -rf "$work"
}

# osmesa_pinned_sources NATRON_SRC MESA_VERSION LLVM_VERSION COMMIT WHAT: the "file" and "git" lines of
# OSMesa, GLU and LLVM, from the pins of the Linux SDK's osmesa.sh: its Mesa, GLU and LLVM tarballs,
# and osmesa-install at COMMIT (empty: osmesa.sh's). Fails if WHAT (an install, a PKGBUILD) has
# another MESA_VERSION or LLVM_VERSION than osmesa.sh
osmesa_pinned_sources() {
    local pins="$1/tools/jenkins/include/scripts/pkg/osmesa.sh"
    [ -f "$pins" ] || die "no $pins (the OSMesa pins)"
    (
        set +u
        eval "$(osmesa_pins "$pins")"
        [ "$2" = "$OSMESA_VERSION" ] || die "$5 has Mesa ${2:-(unknown)}, osmesa.sh pins $OSMESA_VERSION"
        [ "$3" = "$OSMESA_LLVM_VERSION" ] || die "$5 has LLVM ${3:-(unknown)}, osmesa.sh pins $OSMESA_LLVM_VERSION"
        osmesa_pin_files
        tab git osmesa-install "$OSMESA_INSTALL_GIT" "${4:-$OSMESA_INSTALL_COMMIT}"
    )
}

# osmesa_pins OSMESA_SH: the OSMESA_* assignments of osmesa.sh (Natron's own file), to eval
osmesa_pins() {
    grep -E '^OSMESA_[A-Z0-9_]+=' "$1" | tr -d '\r'
}

# osmesa_pin_files: the "file" lines of the Mesa, GLU and LLVM tarballs of the OSMESA_* pins (eval'd)
# shellcheck disable=SC2154 # (osmesa.sh's)
osmesa_pin_files() {
    tab file "$OSMESA_TAR" "$OSMESA_SHA256" "$OSMESA_SITE/$OSMESA_TAR"
    tab file "$OSMESA_GLU_TAR" "$OSMESA_GLU_SHA256" "$OSMESA_GLU_SITE/$OSMESA_GLU_TAR"
    tab file "$OSMESA_LLVM_TAR" "$OSMESA_LLVM_SHA256" "$OSMESA_LLVM_SITE/$OSMESA_LLVM_TAR"
}

# osmesa_pkgbuild_var PKGBUILD VAR: VAR of Natron's osmesa PKGBUILD (_osmesa, _llvm, _commit), sourced
# for an MSYS2 environment (its archives differ per environment, not these)
osmesa_pkgbuild_var() {
    # shellcheck disable=SC1090
    (set +eu; MSYSTEM=${MSYSTEM:-UCRT64} MINGW_PACKAGE_PREFIX=${MINGW_PACKAGE_PREFIX:-mingw-w64-ucrt-x86_64} source "$1" > /dev/null 2>&1
     eval "echo \"\${$2:-}\"")
}

# osmesa_sources NATRON_SRC OSMESA_DIR[:LLVM_DIR] PLATFORM: osmesa_pinned_sources for the OSMesa and
# LLVM installed there (-M)
osmesa_sources() {
    local dir="${2%%:*}" llvm mesa_ver llvm_ver commit
    llvm=${2#*:}
    if [ "$llvm" = "$2" ]; then llvm="$dir/../llvm"; fi
    [ -f "$dir/lib/pkgconfig/osmesa.pc" ] || die "collect -M: no OSMesa in $dir (lib/pkgconfig/osmesa.pc)"
    [ -f "$llvm/include/llvm/Config/llvm-config.h" ] || die "collect -M: no LLVM in $llvm (include/llvm/Config/llvm-config.h)"
    mesa_ver=$(awk '/^Version:/ { print $2; exit }' "$dir/lib/pkgconfig/osmesa.pc")
    # (llvm-config.h has CRLFs on Windows)
    llvm_ver=$(tr -d '\r' < "$llvm/include/llvm/Config/llvm-config.h" | sed -n 's/^#define LLVM_VERSION_STRING "\(.*\)"$/\1/p')
    # the osmesa-install commit: the install's stamp (macOS: provision.sh's), else, on Windows, the
    # _commit of Natron's osmesa package (osmesa-install's prebuilt archive), else osmesa.sh's
    commit=""
    if [ -f "$dir/osmesa-install-commit" ]; then
        commit=$(tr -d ' \r\n' < "$dir/osmesa-install-commit")
    elif [ "$3" = windows ]; then
        local pb="$1/tools/MINGW-packages/mingw-w64-osmesa/PKGBUILD" pkg want have
        commit=$(osmesa_pkgbuild_var "$pb" _commit)
        [ -n "$commit" ] || die "collect -M: no _commit in $pb"
        # (only if the installed package is that PKGBUILD's: a new release bumps its pkgrel)
        pkg=${MINGW_PACKAGE_PREFIX:-mingw-w64-ucrt-x86_64}-osmesa
        want=$(osmesa_pkgbuild_var "$pb" pkgver)-$(osmesa_pkgbuild_var "$pb" pkgrel)
        have=$(pacman -Q "$pkg" 2> /dev/null | awk '{ print $2 }' || true)
        [ "$have" = "$want" ] ||
            die "collect -M: $pkg is ${have:-not installed}, its PKGBUILD ($pb) is $want: install the package of that PKGBUILD"
    fi
    osmesa_pinned_sources "$1" "$mesa_ver" "$llvm_ver" "$commit" "collect -M: the OSMesa and LLVM of $dir"
}

# extra_files FILES...: the "file" lines of the -f lists, "<name><TAB><sha256><TAB><urls>[<TAB><size>]"
# lines ("#" starts a comment; urls: separated by spaces). The sha256 is mandatory (the content
# that the build used), the size optional (stage then checks the mirror's copy, as for MacPorts).
# A name is a path under Third_Party/Sources that the other files and folders of the mirror don't
# use: plain characters, not under git/, MacPorts/, MSYS2*/, sha256-*/ or a package's folder
extra_files() {
    local f name sha urls size rest top
    for f; do
        [ -f "$f" ] || die "collect -f: no file $f"
        while IFS=$'\t' read -r name sha urls size rest || [ -n "$name" ]; do
            case "$name" in \#*|"") continue ;; esac
            [ -z "$rest" ] && [[ "$sha" =~ ^[0-9a-f]{64}$ ]] && [[ "$urls" =~ ^[a-z]+://[^[:space:]]+(\ [a-z]+://[^[:space:]]+)*$ ]] &&
                [[ "$size" =~ ^[0-9]*$ ]] ||
                die "collect -f $f: not \"<name><TAB><sha256><TAB><urls>[<TAB><size>]\": $name"
            top=${name%%/*}
            if ! [[ "$name" =~ ^[A-Za-z0-9_+-][A-Za-z0-9._+-]*(/[A-Za-z0-9_+-][A-Za-z0-9._+-]*)*$ ]] ||
                [[ "/$name/" == */../* ]] ||
                { [ "$top" != "$name" ] && [[ "$top" =~ ^(git|MacPorts|MSYS2.*|sha256-.*|Natron-.*|.*-[0-9a-f]{7,})$ ]]; }; then
                die "collect -f $f: $name is not a path of its own under Third_Party/Sources"
            fi
            tab file "$name" "$sha" "$urls" ${size:+"$size"}
        done < "$f"
    done
}

# plugin_upstream: the upstream files of G'MIC, CImg and pocketfft, which the plug-ins build from
# and Natron's SDK doesn't have, as "file" lines: every Natron package lists them (they are part
# of its source: it bundles those plug-ins), so that Natron's mirrors have them for the plug-in
# repositories' bundles, which copy none (plugin_files). When a plug-in repository changes one of
# these pins (openfx-gmic's GMICVER, openfx-misc's CImg/CImgVersion.mk, SupportExt's pocketfft),
# add its new file here first; the old lines stay while a published bundle points to them.
plugin_upstream() {
    tab file gmic_4.1.1.tar.gz 75edac80b2ea682612fb59f746f27a699e63ea478a0ab4cc35548922508a53cc \
        "https://github.com/GreycLab/gmic/releases/download/v.4.1.1/gmic_4.1.1.tar.gz https://gmic.eu/files/source/gmic_4.1.1.tar.gz" 20859822
    tab file CImg/86d066da5377ce964e02b9edd589a1529266becb/CImg.h e260a53cb85ff2dfd811e26665b48c939b0e52f21f03ef03dd9e5c16f076a7c3 \
        https://raw.githubusercontent.com/dtschump/CImg/86d066da5377ce964e02b9edd589a1529266becb/CImg.h 3626175
    tab file CImg/86d066da5377ce964e02b9edd589a1529266becb/plugins/inpaint.h 9885094d2e8972dfe930af0afb90e8f14e6b7224455fe618a1881544b7663b13 \
        https://raw.githubusercontent.com/dtschump/CImg/86d066da5377ce964e02b9edd589a1529266becb/plugins/inpaint.h 23600
    tab file pocketfft/2b80f5e8f323e5c5f5aa8f4f579265d9c364728d/pocketfft_hdronly.h c24d4e4ad1bc3a4b58fe658b90f3675588d5cb73787fb728e439fa1135c1fe5d \
        https://raw.githubusercontent.com/mreineck/pocketfft/2b80f5e8f323e5c5f5aa8f4f579265d9c364728d/pocketfft_hdronly.h 121516
}

# plugin_urls: the URLs (an ERE) whose files a plug-in bundle points to, not mirrored: the source
# packages of Ubuntu and Debian, and the release archives of zlib and libpng (openfx-gmic's static
# builds and vcpkg's ports); plugin_files also refuses a "." or ".." path segment
plugin_urls() {
    echo '^https?://(([a-z0-9-]+\.)*(ubuntu\.com|debian\.org|launchpad\.net|launchpadlibrarian\.net)/|github\.com/(madler/zlib|pnggroup/libpng)/|download\.sourceforge\.net/libpng/)'
}

# mirrored_files MANIFEST: the "file" lines of a plug-in bundle's MANIFEST (-: the standard input)
# that Natron's mirrors have for it: all but those whose URLs are all of plugin_urls (a
# distribution's source packages, zlib's and libpng's archives), which its SOURCES.txt points to
# at their URLs
mirrored_files() {
    PLUGIN_URLS=$(plugin_urls) awk -F'\t' 'BEGIN { urls = ENVIRON["PLUGIN_URLS"] }
        $1 != "file" { next }
        {
            k = split($4, u, " "); ok = k > 0
            for (i = 1; i <= k; i++) if (u[i] !~ urls || u[i] ~ /\/\.\.?(\/|$)/) ok = 0
            if (!ok) print
        }' "$1"
}

# unlisted LIST: the "file" lines of the standard input whose path and sha256 are not in LIST
unlisted() {
    awk -F'\t' 'NR == FNR { if ($1 == "file") k[$2 "\t" $3] = 1; next } !(($2 "\t" $3) in k)' "$1" -
}

# plugin_files NATRON_SRC: fails unless each "file" line of the standard input (a plug-in bundle's
# -f files) is on Natron's mirrors, by its path and sha256: one of plugin_upstream, of the OSMesa
# tarballs that NATRON_SRC's osmesa.sh pins (if it has it), or of the Linux SDK's sources at
# NATRON_SRC (if it has the SDK's scripts: the list of the Linux SDK that tools/sdk-pins.txt pins
# there for SDK_FLAVOUR, default qt5, whose key hashes these scripts, and which every Linux
# package lists); or has only URLs of plugin_urls. Local: no network
plugin_files() {
    local pins="$1/tools/jenkins/include/scripts/pkg/osmesa.sh" known rest a hint=""
    known=$(mktemp)
    rest=$(mktemp)
    plugin_upstream > "$known"
    if [ -f "$pins" ]; then (set +u; eval "$(osmesa_pins "$pins")"; osmesa_pin_files) >> "$known"; fi
    mirrored_files - | unlisted "$known" > "$rest"
    # (the Linux SDK's list, only if a file is in none of these: build-Linux-sdk.sh's SOURCES_LIST,
    # which reads no other file, for both architectures, whose files Natron's mirrors both have; if
    # it can't be read, the files are reported below, with the reason)
    if [ -s "$rest" ]; then
        if [ ! -f "$1/tools/jenkins/include/scripts/build-Linux-sdk.sh" ] || [ ! -f "$1/tools/jenkins/sdk-common.sh" ]; then
            hint=" (the Linux SDK's list, whose files pass by their path and sha256, was not read: the Natron checkout has no tools/jenkins/sdk-common.sh or tools/jenkins/include/scripts/)"
        elif (for a in x86_64 aarch64; do collect_linux "$1" "$known.sdk" "$a"; done); then
            cat "$known.sdk" >> "$known"
            unlisted "$known" < "$rest" > "$rest.2"
            mv "$rest.2" "$rest"
        else
            hint=" (the Linux SDK's list, whose files pass by their path and sha256, was not read: its SOURCES_LIST failed, above)"
        fi
        rm -f "$known.sdk"
    fi
    awk -F'\t' '
        NR == FNR { if ($1 == "file") sha[$2] = $3; next }
        {
            if ($2 in sha) print "not on Natron'"'"'s mirrors: " $2 " (sha256 " $3 ", Natron'"'"'s list has " sha[$2] ")" > "/dev/stderr"
            else print "not on Natron'"'"'s mirrors: " $2 > "/dev/stderr"
            bad = 1
        }
        END { exit bad }' "$known" "$rest" || {
        rm -f "$known" "$rest"
        die "a plug-in bundle copies no upstream file: add the files above to plugin_upstream in Natron's tools/license/source-archive.sh (\"The plug-in repositories' bundles\" in Documentation/source/maintainers/sdk-source-mirror.rst), then use that Natron commit$hint"
    }
    rm -f "$known" "$rest"
}

# sdk_line DIR PLATFORM ARCH OPTION: the "sdk" line of the SDK whose "collect -S" output is DIR
# (its sources.tar.xz, extracted), given to collect with OPTION (-K, -P); PLATFORM and ARCH: the
# bundle's, and the SDK's platform must be <PLATFORM>-sdk-<ARCH> or <PLATFORM>-qt6-sdk-<ARCH> (either
# flavour)
sdk_line() {
    local m="$1/SOURCES-MANIFEST.txt" want="$2-sdk-$3" want6="$2-qt6-sdk-$3"
    [ -f "$m" ] || die "collect $4: $1 has no SOURCES-MANIFEST.txt"
    grep -q -x -F -e "$(tab platform "$want")" -e "$(tab platform "$want6")" "$m" ||
        die "collect $4: $m is not the $want or $want6 SDK's (collect -S): $(awk -F'\t' '$1 == "platform" { print $2 }' "$m")"
    tab sdk "$(awk -F'\t' '$1 == "id" { print $2 }' "$m")" "$(awk -F'\t' '$1 == "platform" { print $2 }' "$m")"
}

# sdk_sources DIR PLATFORM ARCH: the "sdk" line (sdk_line) and the sources of the SDK whose
# "collect -S" output is DIR (-K)
sdk_sources() {
    sdk_line "$1" "$2" "$3" -K
    awk -F'\t' '$1 ~ /^(file|git|port|portstree|package)$/' "$1/SOURCES-MANIFEST.txt"
}

cmd_collect() {
    local platform="" arch="" natron="" out="" sources_txt="" gitdirs=() files=() opt g commit="" id="" manifest
    local nosdk=0 sdkdir="" sdkline="" ncommit nurl c sdkcommit sdkplat re barch version=${NATRON_VERSION:-}
    SDK=0
    NOSDK=0
    NOSOURCE_RE=""
    STATIC_OWNERS=()
    osmesa=""
    OPTIND=1
    PREV_SOURCES=""
    while getopts SNp:a:n:c:i:o:s:g:f:K:l:M:x:P: opt; do
        case "$opt" in
            S) SDK=1 ;; N) nosdk=1 NOSDK=1 ;; K) sdkdir=$OPTARG ;; i) id=$OPTARG ;; P) PREV_SOURCES=$OPTARG ;;
            x) NOSOURCE_RE="${NOSOURCE_RE:+$NOSOURCE_RE|}$OPTARG" ;;
            p) platform=$OPTARG ;; a) arch=$OPTARG ;; n) natron=$OPTARG ;; c) commit=$OPTARG ;; o) out=$OPTARG ;;
            s) sources_txt=$OPTARG ;; g) gitdirs+=("$OPTARG") ;; f) files+=("$OPTARG") ;; l) STATIC_OWNERS+=("$OPTARG") ;; M) osmesa=$OPTARG ;;
            *) die "collect: bad option" ;;
        esac
    done
    shift $((OPTIND - 1))
    [ -n "$platform" ] && [ -n "$arch" ] && [ -d "$natron" ] && [ -n "$out" ] && [ -n "$sources_txt" ] ||
        die "usage: collect [-S] [-P PREV_SOURCES] [-N] -p linux|macos|windows -a ARCH[-LABEL] -n NATRON_SRC [-c COMMIT] [-i ID] [-K SDK_SOURCES] -o DIR -s SOURCES_TXT [-g GITDIR]... [-f FILES]... [-l PORT_OR_PACKAGE]... [-M OSMESA_DIR[:LLVM_DIR]] [-x ERE]... [DIR]..."
    case "$platform" in linux|macos|windows) ;; *) die "collect: unknown platform $platform" ;; esac
    # -a ARCH[-LABEL]: the platform is <platform>-ARCH[-LABEL], so that two bundles of one commit
    # and one architecture (openfx-io's Rocky Linux 9 and Ubuntu 24.04 ones) have their own
    # manifest and archive (stage takes one DIR per platform); the SDK and the Linux sources
    # are ARCH's. It goes into file and asset names: letters, digits and "_" in ARCH, and also
    # "." and "-" in LABEL (no "+", "/" or space).
    re='^[A-Za-z0-9_]+(-[A-Za-z0-9._-]+)?$'
    [[ "$arch" =~ $re ]] || die "collect: -a $arch is not ARCH or ARCH-LABEL (letters, digits and _ in ARCH; also . and - in LABEL)"
    barch=${arch%%-*}
    if [ "$platform" = linux ]; then
        case "$barch" in x86_64|aarch64) ;; *) die "collect -p linux: unknown architecture $barch (x86_64 or aarch64)" ;; esac
    fi
    # an SDK's platform name: <platform>-sdk, <platform>-qt6-sdk for the qt6 SDKs of Linux and macOS
    case "${SDK_FLAVOUR:-qt5}" in
        qt5) sdkplat=$platform-sdk ;;
        qt6) if [ "$platform" = windows ]; then sdkplat=$platform-sdk; else sdkplat=$platform-qt6-sdk; fi ;;
        *) die "collect: SDK_FLAVOUR is qt5 or qt6, not $SDK_FLAVOUR" ;;
    esac
    if [ "$SDK" = 1 ] && { [ -n "$id$sdkdir" ] || [ "$nosdk" = 1 ]; }; then die "collect: -S is an SDK's own sources: no -i, -K or -N"; fi
    if [ ${#STATIC_OWNERS[@]} -gt 0 ] && { [ "$platform" = linux ] || [ "$SDK" = 1 ] || [ "$nosdk" = 1 ]; }; then
        die "collect -l: is for the ports and packages of a macOS or Windows package or bundle (no -S or -N; Linux lists every source of its SDK)"
    fi
    if [ -n "$osmesa" ] && { [ "$platform" = linux ] || [ "$nosdk" = 1 ]; }; then
        die "collect -M: is for macOS and Windows (Linux lists every source of its SDK, osmesa.sh's included; no -N)"
    fi
    if [ "$nosdk" = 1 ] && [ -n "$sdkdir" ]; then die "collect: -N (no SDK) and -K (an SDK's sources) together"; fi
    if [ -n "$sdkdir" ] && [ "$platform" != linux ]; then die "collect: -K is for the Linux SDK archive (-p linux)"; fi
    if [ -n "$PREV_SOURCES" ] && { [ "$platform" != macos ] || [ "$nosdk" = 1 ]; }; then die "collect: -P is for macOS, with the sources of an SDK (-p macos, no -N)"; fi
    if [ -n "$PREV_SOURCES" ] && [ ! -f "$PREV_SOURCES/SOURCES-MANIFEST.txt" ]; then die "collect -P: $PREV_SOURCES has no SOURCES-MANIFEST.txt"; fi
    # (a package's or bundle's: the sources of the SDK of its architecture, either flavour; checked
    # before anything is written)
    sdkline=""
    if [ -n "$PREV_SOURCES" ] && [ "$SDK" = 0 ]; then sdkline=$(sdk_line "$PREV_SOURCES" macos "$barch" -P); fi
    for g in "$@"; do [ -d "$g" ] || die "collect: no directory $g"; done
    # (-c: the commit of NATRON_SRC)
    ncommit=${commit:-$(git -C "$natron" rev-parse HEAD)}
    [[ "$ncommit" =~ ^[0-9a-f]{40}$ ]] || die "collect: $ncommit is not a full commit sha"
    if [ -n "$id" ]; then
        # a plug-in repository's bundle: <repo>-<commit> of the plug-in checkout
        [[ "$id" =~ ^[A-Za-z][A-Za-z0-9._+-]*-[0-9a-f]{40}$ ]] || die "collect -i: $id is not <repo>-<full commit sha>"
        [ "${id%-*}" != Natron ] || die "collect -i: is for a plug-in repository's bundle, not Natron's"
        if [ "$platform" = linux ] && [ -z "$sdkdir" ] && [ "$nosdk" = 0 ]; then
            die "collect -i -p linux: give the SDK archive's sources (-K) or -N: the list at NATRON_SRC's commit could be another SDK's"
        fi
        commit=${id##*-}
        version=${SOURCE_ARCHIVE_VERSION:-}
    else
        commit=$ncommit
        id="Natron-$commit"
    fi
    rm -rf "$out"
    mkdir -p "$out"
    manifest="$out/SOURCES-MANIFEST.txt"
    {
        echo "# The sources of a Natron package, written by tools/license/source-archive.sh collect"
        tab id "$id"
        tab commit "$commit"
        if [ "$SDK" = 1 ]; then tab platform "$sdkplat-$arch"; else tab platform "$platform-$arch"; fi
        tab version "$version"
    } > "$manifest"
    for g in ${gitdirs[@]+"${gitdirs[@]}"}; do
        [ -d "$g" ] || continue
        tab git "$(basename "$g")" "$(git -C "$g" config --get remote.origin.url)" "$(git -C "$g" rev-parse HEAD)" >> "$manifest"
    done
    if [ "$id" != "Natron-$commit" ]; then
        # the build scripts of a plug-in bundle's libraries and of its licences: Natron's tree, at
        # NATRON_SRC's commit and at the SDK's
        # (the canonical URL, not the checkout's remote: a local run may have an ssh URL or a path)
        nurl=https://github.com/NatronGitHub/Natron
        sdkcommit=""
        if [ -n "$sdkdir" ]; then sdkcommit=$(awk -F'\t' '$1 == "commit" { print $2 }' "$sdkdir/SOURCES-MANIFEST.txt" 2> /dev/null || true); fi
        for c in "$ncommit" ${sdkcommit:+"$sdkcommit"}; do
            tab git Natron "$nurl" "$c"
        done | sort -u >> "$manifest"
    fi
    if [ ${#files[@]} -gt 0 ]; then
        g=$(mktemp)
        extra_files "${files[@]}" > "$g"
        # (a plug-in bundle copies no upstream file: Natron's mirrors must have them)
        if [ "$id" != "Natron-$commit" ]; then plugin_files "$natron" < "$g"; fi
        cat "$g" >> "$manifest"
        rm -f "$g"
    fi
    # (a Natron package: also the plug-ins' upstream files that its SDK doesn't have)
    if [ "$id" = "Natron-$commit" ] && [ "$SDK" = 0 ]; then plugin_upstream >> "$manifest"; fi
    if [ -n "$osmesa" ]; then osmesa_sources "$natron" "$osmesa" "$platform" >> "$manifest"; fi
    if [ -n "$sdkdir" ]; then
        # the SDK's own list, exact, instead of the platform's listing (the Linux SDK archive)
        sdk_sources "$sdkdir" "$platform" "$barch" >> "$manifest"
    elif [ "$nosdk" = 1 ]; then
        # no SDK: every bundled library is unmapped, unless -x matches it
        if [ $# -gt 0 ]; then
            g=$(mktemp)
            bundled_binaries "$@" | awk '{ print "-\t" $0 }' > "$g"
            unmapped "$g" >> "$manifest"
            rm -f "$g"
        fi
    else
        case "$platform" in
            linux) collect_linux "$natron" "$manifest" "$barch" ;;
            macos)
                # (the SDK whose sources -P gives, for a package or a bundle)
                if [ -n "$sdkline" ]; then echo "$sdkline" >> "$manifest"; fi
                collect_macos "$out" "$manifest" "$@" ;;
            windows) collect_windows "$natron" "$manifest" "$@" ;;
        esac
    fi
    if [ "$SDK" = 1 ]; then platform=$sdkplat; fi
    write_sources_txt "$sources_txt" "$id" "$platform-$arch" "$version"
    [ "$sources_txt" -ef "$out/SOURCES.txt" ] || cp "$sources_txt" "$out/SOURCES.txt"
    if grep -q "^unmapped" "$manifest"; then
        echo "Warning: bundled libraries that no package owns (stage will refuse this manifest):" >&2
        grep "^unmapped" "$manifest" | cut -f2 >&2
        if [ "${SOURCE_ARCHIVE_STRICT:-}" = 1 ]; then exit 1; fi
    fi
    echo "$manifest: $(grep -c -E '^(file|git)' "$manifest") sources"
}

# mirror_listing USER LISTING OUT: "<size> <path>" of every file on the mirror, the path relative
# to Third_Party/Sources: from LISTING if given (a file in that format), else read (read-only)
# with sftp, one batch of "ls -la <dir>" per depth of the tree (-a: also the names that start
# with ".", as rsync listed them). Not rsync --list-only:
# SourceForge's restricted shell refuses the --dirs that openrsync (macOS's /usr/bin/rsync since
# macOS 15) sends ("rsyncsh: rsync option not allowed: --dirs"). SourceForge's sftp gives the
# entries of "ls -la <dir>" by their names alone, so the paths come from the echoed commands.
mirror_listing() {
    local user="$1" listing="$2" out="$3" dirs=. depth=0
    if [ -n "$listing" ]; then
        cp "$listing" "$out"
        return
    fi
    [ -n "$user" ] || die "give the SourceForge user (-u) or a listing (-L)"
    : > "$out"
    while [ -n "$dirs" ]; do
        depth=$((depth + 1))
        [ "$depth" -le 20 ] || die "$SF_DIR on $SF_HOST is more than 20 folders deep"
        # (about a second per folder: 6.5 minutes for the 1320 files of 2026-12, about 400 of
        # whose folders are at one depth)
        { echo "cd $SF_DIR"; while IFS= read -r d; do echo "ls -la \"$d\""; done <<< "$dirs"; } |
            timeout $((300 + 5 * $(wc -l <<< "$dirs"))) sftp -o BatchMode=yes -b - "$user@$SF_HOST" > "$out.raw" ||
            die "cannot list $SF_DIR on $SF_HOST"
        # the files go to OUT, the folders are the next depth's
        dirs=$(awk -v files="$out" '
            /^sftp> ls -la / { d = substr($0, 14); gsub(/^"|"$/, "", d); next }
            /^sftp> / { next }
            { name = $0; sub(/^([^ ]+ +){8}/, "", name); path = (d == "." ? "" : d "/") name }
            /^-/ { print $5 " " path >> files; next }
            /^d/ && name != "." && name != ".." { print path }' "$out.raw")
    done
    rm -f "$out.raw"
}

# upload_rsync: how to call an rsync that SourceForge accepts, for stage's upload commands: "rsync",
# unless it is openrsync (macOS's /usr/bin/rsync since macOS 15), whose --dirs SourceForge's
# restricted shell refuses (mirror_listing); then a warning on the standard error, and the
# commands name rsync 3 by its MacPorts path
upload_rsync() {
    local version
    version=$(rsync --version 2> /dev/null || true)
    if [[ "${version%%$'\n'*}" == *openrsync* ]]; then
        echo "Warning: rsync is openrsync ($(command -v rsync)), which SourceForge refuses (\"rsync option not allowed: --dirs\"): the commands below use rsync 3 (port install rsync)" >&2
        echo /opt/local/bin/rsync
    else
        echo rsync
    fi
}

# on_mirror LISTING PATH: PATH is a file of the mirror's LISTING
on_mirror() { awk -v p="$2" '{ sub(/^[0-9]+ /, "") } $0 == p { found = 1 } END { exit !found }' "$1"; }
# mirror_size LISTING PATH: the size of PATH on the mirror, empty if it isn't there
mirror_size() { awk -v p="$2" '{ s = $1; sub(/^[0-9]+ /, "") } $0 == p { print s; exit }' "$1"; }

# sha_dest DEST SHA: where the content SHA of the file DEST goes when DEST already has another
# content: <dir>/sha256-<SHA>/<name>
sha_dest() {
    case "$1" in
        */*) echo "${1%/*}/sha256-$2/${1##*/}" ;;
        *) echo "sha256-$2/$1" ;;
    esac
}

# resolve_dest LISTING DEST SHA SIZE: the path of the file DEST of a manifest on the mirror: DEST,
# unless the manifest pins its SHA and the mirror's DEST has another content, an older one of the
# same name (a distfile replaced upstream): then sha_dest. Another content: another size than
# the manifest's SIZE (MacPorts: the Portfile's checksums), or another sha256 than SHA where the
# listing gives it (GitHub's digests)
resolve_dest() {
    local size msha
    size=$(mirror_size "$1" "$2")
    msha=$(mirror_sha "$1" "$2")
    if [ "$3" != - ] && { { [ -n "$4" ] && [ -n "$size" ] && [ "$size" != "$4" ]; } ||
            { [ -n "$msha" ] && [ "$msha" != - ] && [ "$msha" != "$3" ]; }; }; then
        sha_dest "$2" "$3"
    else
        echo "$2"
    fi
}

# fetch DEST SHA URL...: download into DEST the first URL that works and, unless SHA is -, gives
# the file of sha256 SHA: a URL that serves other bytes is skipped for the next one (a server that
# builds its archives on the fly, such as Codeberg's archive/<tag>.tar.gz, can change them, while
# a mirror such as distfiles.macports.org keeps the pinned file)
fetch() {
    local dest="$1" want="$2" url got
    shift 2
    mkdir -p "$(dirname "$dest")"
    for url in "$@"; do
        # (a download that leaves no file, or an empty one, fails too, whatever curl's status: a
        # second safeguard behind --retry-all-errors, which makes Apple's curl 8.14.1 exit 22 on
        # an HTTP 404 with -f --retry; it also covers an empty 200, or any curl that exits 0
        # without a file)
        : > "$dest.part"
        # (a stalled server: the next URL)
        if curl -fsSL --retry 3 --retry-delay 10 --retry-all-errors --connect-timeout 30 --speed-limit 1024 --speed-time 120 -o "$dest.part" "$url"; then
            mv "$dest.part" "$dest"
            if [ -s "$dest" ]; then
                [ "$want" != - ] || return 0
                got=$(sha256 "$dest")
                [ "$got" != "$want" ] || return 0
                echo "$url: sha256 $got, expected $want: trying the next URL" >&2
            fi
        fi
    done
    rm -f "$dest.part" "$dest"
    return 1
}

# macports_url DEST: MacPorts' own copy of a distfile MacPorts/<port>/[sha256-<sha>/]<file>, the
# last resort (distfiles.macports.org/<port>/<file>: there if the port's dist_subdir is its name;
# a lost distfile can still be there); nothing for another file
macports_url() {
    local p
    case "$1" in
        MacPorts/*/*) p=${1#MacPorts/}; echo "https://distfiles.macports.org/${p%%/*}/${1##*/}" ;;
    esac
}

# git_archive NAME URL COMMIT OUT [DEST]: OUT.tar.xz with the tree of COMMIT and its submodules. A
# COMMIT that the clone lacks (no branch or tag of URL has it any more: a rebased or deleted
# branch) is fetched by its sha, which GitHub serves until it garbage-collects it; git submodule
# update does the same for the commits of the submodules. A URL that can't be cloned
# (invent.kde.org refuses GitHub's runners with an HTTP 403): the archive DEST of SourceForge, if
# DEST is given and SourceForge has it.
git_archive() {
    local name="$1" url="$2" commit="$3" out="$4" dest="${5:-}" work
    work=$(mktemp -d)
    if ! git clone -q "$url" "$work/$name"; then
        rm -rf "$work"
        [ -n "$dest" ] || die "cannot clone $url"
        # (a web page or a cut download is no archive)
        if fetch "$out" - "$SF_DOWNLOAD/$dest" && tar -tJf "$out" > /dev/null; then
            echo "$url can't be cloned: took $dest from SourceForge" >&2
            return
        fi
        rm -f "$out"
        die "cannot clone $url, and cannot download $dest from SourceForge"
    fi
    if ! git -C "$work/$name" cat-file -e "$commit^{commit}" 2> /dev/null; then
        echo "$commit is on no branch or tag of $url: fetching it by its sha" >&2
        if ! git -C "$work/$name" fetch -q --depth 1 origin "$commit"; then
            rm -rf "$work"
            die "cannot check out $url at $commit: on no branch or tag, and it can't be fetched by its sha"
        fi
    fi
    git -C "$work/$name" checkout -q "$commit" || { rm -rf "$work"; die "cannot check out $url at $commit"; }
    git -C "$work/$name" submodule -q update --init --recursive ||
        { rm -rf "$work"; die "cannot check out the submodules of $url at $commit"; }
    mkdir -p "$(dirname "$out")"
    (cd "$work" && tar --exclude=.git -cf - "$name" | xz -6 -T0 > "$out.part") && mv "$out.part" "$out"
    rm -rf "$work"
}

# --- the copy on GitHub (gh: GH_TOKEN, GH_REPO)

# The asset names of the paths of the mirror, and back, in awk (mawk: no {n} intervals). enc PATH:
# the asset of an upstream file; dec NAME: its path; is_id S: S is <name>-<40 hex digits>, the
# folder of a package; asset PATH: the asset of any PATH ("" for a subfolder of a package's
# folder); folder_path NAME: the path of the asset NAME of a package's folder ("" if it is not one)
GH_AWK='
function init(  i) { for (i = 1; i < 256; i++) ord[sprintf("%c", i)] = i; hexd = "0123456789ABCDEF" }
function enc(s,  i, c, o) {
    o = ""
    for (i = 1; i <= length(s); i++) { c = substr(s, i, 1); o = o (c ~ /^[A-Za-z0-9._-]$/ ? c : sprintf("+%02X", ord[c])) }
    return o
}
function dec(s,  i, c, o) {
    o = ""
    for (i = 1; i <= length(s); i++) {
        c = substr(s, i, 1)
        if (c == "+") { o = o sprintf("%c", 16 * (index(hexd, substr(s, i + 1, 1)) - 1) + index(hexd, substr(s, i + 2, 1)) - 1); i += 2 }
        else o = o c
    }
    return o
}
function is_id(s,  h) { h = substr(s, length(s) - 39); return length(s) > 41 && substr(s, length(s) - 40, 1) == "-" && length(h) == 40 && h !~ /[^0-9a-f]/ }
function top(p) { sub(/\/.*/, "", p); return p }
function asset(p,  t, f) {
    t = top(p)
    if (t == p || !is_id(t)) return enc(p)
    f = substr(p, length(t) + 2)
    if (index(f, "/")) return ""
    return index(f, t "-") == 1 ? f : t "-" f
}
function folder_path(a,  i, id, rest) {
    for (i = 2; i + 41 <= length(a); i++)
        if (substr(a, i + 41, 1) == "-" && is_id(substr(a, 1, i + 40))) {
            id = substr(a, 1, i + 40); rest = substr(a, i + 42)
            return id "/" (rest ~ /^SOURCES-MANIFEST-/ ? rest : id "-" rest)
        }
    return ""
}
'

# gh_retry ARG...: gh ARG..., again after each wait of GH_RETRY when GitHub refuses it for its
# rate limits or it fails on a server or network error; its output only once it succeeds.
# GH_RETRIED: 1 if it tried again (an upload that failed part-way may have left its asset)
GH_RETRIED=0
gh_retry() {
    local w out err
    GH_RETRIED=0
    out=$(mktemp "${TMPDIR:-/tmp}/source-archive.XXXXXX")
    err=$(mktemp "${TMPDIR:-/tmp}/source-archive.XXXXXX")
    for w in $GH_RETRY -; do
        if gh "$@" > "$out" 2> "$err"; then
            cat "$out"
            rm -f "$out" "$err"
            return 0
        fi
        cat "$err" >&2
        if [ "$w" = - ] || ! grep -qiE 'rate limit|HTTP (429|5[0-9][0-9])|timed? ?out|connection (reset|refused)|TLS handshake|unexpected EOF|deadline exceeded|no such host' "$err"; then
            break
        fi
        echo "gh $1 $2 $3: GitHub refused or failed (above): again in $w s" >&2
        GH_RETRIED=1
        sleep "$w"
    done
    rm -f "$out" "$err"
    return 1
}

# gh_listing TAG OUT: the copy on GitHub as a mirror listing, OUT ("<size> <path>" lines, as
# mirror_listing), with OUT.map ("<path><TAB><release><TAB><asset>"), OUT.sha ("<path><TAB><sha256>",
# the asset's digest, "-" if GitHub gives none) and OUT.upstream ("<release> <number of assets>"
# of each natron-sources-upstream-<N>, in order): the files of the upstream releases, and those
# of the packages' folders on TAG; only the complete assets (state "uploaded": an upload cut
# short leaves another). A path on two releases (two jobs that uploaded it at once) is that of
# the first. OUT.count: the number of assets of TAG. TAG "-": the upstream releases only. Only
# reads; adds the releases to GH_SEEN.
gh_listing() {
    local tag="$1" out="$2" t q
    q='.assets[] | "\(.state) \(.size) \(.digest // "-") \(.name)"'
    : > "$out"; : > "$out.map"; : > "$out.sha"; : > "$out.upstream"; : > "$out.raw"
    gh_retry release list --limit 1000 --json tagName --jq '.[].tagName' > "$out.tags" || die "cannot list the releases${GH_REPO:+ of $GH_REPO}"
    GH_SEEN=" $(tr '\n' ' ' < "$out.tags")"
    # (a release tag's sources: their release first, before anything is downloaded or uploaded)
    if [ -n "$GH_RELEASE_TAG" ] && [ "$tag" = "$(sources_of_tag "$GH_RELEASE_TAG")" ] && ! grep -qxF -- "$tag" "$out.tags"; then
        rm -f "$out.tags"
        no_sources_release
    fi
    grep -E "^$GH_UPSTREAM-[0-9]+\$" "$out.tags" | sort -t- -k4,4n > "$out.utags" || true
    while read -r t; do
        gh_retry release view "$t" --json assets --jq "$q" > "$out.one" || die "cannot read the release $t"
        sed "s|^|u $t |" "$out.one" >> "$out.raw"
        echo "$t $(wc -l < "$out.one" | tr -d ' ')" >> "$out.upstream"
    done < "$out.utags"
    if [ "$tag" != - ] && grep -qxF -- "$tag" "$out.tags"; then
        gh_retry release view "$tag" --json assets --jq "$q" > "$out.one" || die "cannot read the release $tag"
        sed "s|^|c $tag |" "$out.one" >> "$out.raw"
        wc -l < "$out.one" | tr -d ' ' > "$out.count"
    else
        echo 0 > "$out.count"
    fi
    awk -v out="$out" "$GH_AWK"'
        BEGIN { init() }
        $3 == "uploaded" {
            t = $2; b = $6
            p = ($1 == "u") ? dec(b) : folder_path(b)
            if (p == "") next
            if (!(p in rel)) { rel[p] = t; name[p] = b; order[++k] = p }
            if (rel[p] != t) next
            size[p] = $4
            sha[p] = ($5 ~ /^sha256:/) ? substr($5, 8) : "-"
        }
        END {
            for (i = 1; i <= k; i++) {
                p = order[i]
                print size[p] " " p > out; print p "\t" rel[p] "\t" name[p] > (out ".map"); print p "\t" sha[p] > (out ".sha")
            }
        }' "$out.raw"
    rm -f "$out.raw" "$out.one" "$out.tags" "$out.utags"
}

# mirror_sha LISTING PATH: the sha256 of PATH on the mirror if the listing gives it (GitHub's
# digests), else empty or "-"
mirror_sha() { awk -F'\t' -v p="$2" '$1 == p { print $2; exit }' "$1.sha" 2> /dev/null || true; }

# gh_ensure TAG: the release TAG exists, else it is created, natron-sources and the upstream
# releases as pre-releases, their tags at the head of the default branch, as sdk_release.sh's
# (where they point doesn't matter). Never the release of a release tag's sources: the maintainer
# creates it when tagging (create-sources-release), as CI's GITHUB_TOKEN can't put a tag at the
# release commit once the default branch has changed a workflow file since (HTTP 403, as in
# sdk_release.sh upload)
gh_ensure() {
    local notes name
    case $GH_SEEN in *" $1 "*) return ;; esac
    if gh_retry release view "$1" > /dev/null 2>&1; then GH_SEEN="$GH_SEEN$1 "; return; fi
    name=$(gh_name)
    if [ "$name" != Natron ] && [ "$1" = "$GH_SOURCES" ]; then
        # (a plug-in repository's: Natron's documentation, which isn't in that repository)
        notes="The corresponding source of the bundles of $name (its weekly zips and its releases): for each commit, $name-<commit>-src.tar.xz, and $name-<commit>-sources-<platform>.tar.xz and $name-<commit>-SOURCES-MANIFEST-<platform>.txt for each platform, uploaded by CI with the bundles, and deleted once no bundle of that commit is published (and 30 days at least). The upstream files that the manifests list are not copied here: each bundle's SOURCES.txt says where they are (Natron's mirrors, a distribution's archives, their git repositories). A copy of the folders $name-<commit>/ of $SF_FILES/. Not releases. See \"The plug-in repositories' bundles\" in $GH_DOC."
    elif [ "$1" = "$GH_SOURCES" ]; then
        notes="The corresponding source of Natron's weekly and on-demand packages: for each Natron commit, Natron-<commit>-src.tar.xz, and Natron-<commit>-sources-<platform>.tar.xz and Natron-<commit>-SOURCES-MANIFEST-<platform>.txt for each platform, uploaded by CI with the packages, and deleted once no package of that commit is published (and 30 days at least). The upstream files that the manifests list are on the $GH_UPSTREAM-<N> releases. A copy of the folders Natron-<commit>/ of $SF_FILES/. Not releases. See \"The corresponding source of the packages\" in Documentation/source/maintainers/sdk-source-mirror.rst."
    elif [ -n "$GH_RELEASE_TAG" ] && [ "$1" = "$(sources_of_tag "$GH_RELEASE_TAG")" ]; then
        no_sources_release
    else
        notes="Upstream source archives of Natron's packages (the Linux SDK's tarballs, MacPorts distfiles, MSYS2 source packages, git archives), shared by all of them, as on $SF_FILES/: each asset is named after its path there, with every character other than A-Z a-z 0-9 . _ - written +XX, its hexadecimal code (\"/\" is +2F). Uploaded by CI, never replaced; deleted only from a list that the maintainer approves. A new $GH_UPSTREAM-<N> is started when the newest has $GH_MAX_ASSETS assets. Not releases. See \"The corresponding source of the packages\" in Documentation/source/maintainers/sdk-source-mirror.rst."
    fi
    gh_retry release create "$1" --prerelease --title "$1" --notes "$notes" > /dev/null ||
        gh_retry release view "$1" > /dev/null 2>&1 || # (unless another job created it meanwhile)
        die "cannot create the release $1: create it by hand (gh release create $1 --prerelease), then run this again"
    GH_SEEN="$GH_SEEN$1 "
}

# no_sources_release: fails, the release of GH_RELEASE_TAG's sources missing, with the command
# that creates it
no_sources_release() {
    die "no release $(sources_of_tag "$GH_RELEASE_TAG")${GH_REPO:+ on $GH_REPO}, which holds the sources of $GH_RELEASE_TAG's packages: create it from a maintainer's account (tools/license/source-archive.sh create-sources-release $GH_RELEASE_TAG; see \"Releases\" in Documentation/source/maintainers/github-builds.rst), then run this again. No package is published without its source."
}

# gh_put TAG FILE ASSET: upload FILE to TAG as ASSET, never replacing a complete asset. Returns 0
# once uploaded; 3 if another job uploaded that name meanwhile (left as it is: its content is
# that job's, a generated archive is not the same bytes); 2 when TAG is full (GitHub's 1000
# assets), without uploading. An incomplete asset of that name (an upload cut short, or another
# job's in progress) is read again after each wait of GH_WAIT, and deleted and sent again once it
# is older than GH_STALE seconds, or at once when it is this job's own (an upload that failed
# part-way, then refused when tried again: GH_RETRIED); this job's own upload that the server
# completed anyway (its digest is this file's) returns 0. An upload refused with an HTTP 404 whose
# name isn't listed (another job's upload in progress, which GitHub doesn't list yet) is sent
# again after each wait of GH_WAIT, and fails only after the last; another refusal of a name that
# isn't listed fails at once
gh_put() {
    local tag="$1" f="$2" a="$3" work st date dg n w stale own
    [ "$(filesize "$f")" -lt "$GH_MAX_BYTES" ] ||
        die "$f is $(filesize "$f") bytes, at or over GitHub's 2 GiB limit per asset: split it"
    work=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/source-archive.XXXXXX")
    ln "$f" "$work/$a" 2> /dev/null || cp "$f" "$work/$a"
    sleep "$GH_PACE"
    for w in $GH_WAIT -; do
        # (its errors kept to tell an HTTP 404 from other refusals; the name has a space, which no
        # asset name has)
        if gh_retry release upload "$tag" "$work/$a" > /dev/null 2> "$work/upload errors"; then
            cat "$work/upload errors" >&2; rm -rf "$work"; return 0
        fi
        own=$GH_RETRIED
        cat "$work/upload errors" >&2
        gh_retry release view "$tag" --json assets --jq '.assets[] | "\(.state) \(.updatedAt) \(.digest // "-") \(.name)"' > "$work/assets" ||
            { rm -rf "$work"; die "cannot upload $a to the release $tag"; }
        read -r st date dg < <(awk -v a="$a" '$4 == a { print $1, $2, $3; exit }' "$work/assets") || true
        n=$(wc -l < "$work/assets" | tr -d ' ')
        case $st in
            uploaded)
                rm -rf "$work"
                # (this job's only if it has this file's content: a retried request may also have
                # failed before the upload, and another job uploaded that name meanwhile)
                if [ "$own" = 1 ] && { [ "$dg" = - ] || [ "$dg" = "sha256:$(sha256 "$f")" ]; }; then
                    echo "$a: uploaded (the server completed it)"; return 0
                fi
                echo "$a: already on $tag (uploaded meanwhile)"; return 3 ;;
            "")
                if [ "$n" -ge "$GH_RELEASE_LIMIT" ]; then rm -rf "$work"; return 2; fi
                if [ "$w" = - ] || ! grep -q 'HTTP 404' "$work/upload errors"; then rm -rf "$work"; die "cannot upload $a to the release $tag"; fi
                echo "$a: not on $tag, maybe another job's upload in progress: again in $w s"
                sleep "$w"
                continue ;;
        esac
        stale=$(iso_date $(( ${SOURCE_ARCHIVE_NOW:-$(date +%s)} - GH_STALE )))
        if [ "$own" = 1 ] || [[ "$date" < "$stale" ]] || [ "$w" = - ]; then
            echo "$a: an incomplete asset on $tag (state $st, of $date$([ "$own" = 1 ] && echo ", this job's")): deleting it, then uploading again"
            gh_retry release delete-asset "$tag" "$a" -y ||
                { rm -rf "$work"; die "cannot delete the incomplete asset $a of the release $tag"; }
            gh_retry release upload "$tag" "$work/$a" > /dev/null ||
                { rm -rf "$work"; die "cannot upload $a to the release $tag"; }
            rm -rf "$work"
            return 0
        fi
        echo "$a: an incomplete asset on $tag (state $st, of $date), maybe another job's upload: again in $w s"
        sleep "$w"
    done
}

# gh_verify LISTING TREE PATHS: the assets of LISTING (gh_listing) of the files PATHS (one path of
# TREE per line) have the size and the sha256 of TREE's files (the sha256 only if GitHub gives
# a digest); prints the others
gh_verify() {
    local p want got
    while IFS= read -r p; do
        if ! on_mirror "$1" "$p"; then echo "not on GitHub: $p"; continue; fi
        want=$(filesize "$2/$p") got=$(mirror_size "$1" "$p")
        if [ "$got" != "$want" ]; then echo "another size on GitHub: $p ($got bytes, $want staged)"; continue; fi
        got=$(mirror_sha "$1" "$p")
        if [ "$got" != - ] && [ "$got" != "$(sha256 "$2/$p")" ]; then
            echo "another content on GitHub: $p (sha256 $got, $(sha256 "$2/$p") staged)"
        fi
    done < "$3"
}

cmd_upload() {
    local tag=$GH_SOURCES opt top work kind p a t cur="" count=0 rc n up=0 skip=0
    OPTIND=1
    while getopts R:t: opt; do
        case "$opt" in R) set_repo "$OPTARG" ;; t) release_tag "$OPTARG"; tag=$(sources_of_tag "$OPTARG") ;; *) die "upload: bad option" ;; esac
    done
    shift $((OPTIND - 1))
    [ $# -eq 1 ] && [ -d "$1" ] || die "usage: upload [-R REPO] [-t TAG] TREE (a Third_Party/Sources tree, as stage writes it)"
    top=$1
    work=$(mktemp -d)
    # the upstream files first, the packages' folders last: a folder is there only with its sources
    (cd "$top" && find . -type f | sed 's|^\./||') |
        awk "$GH_AWK"'BEGIN { init() } { t = top($0); print ((t != $0 && is_id(t)) ? 2 : 1) "\t" $0 "\t" asset($0) }' |
        LC_ALL=C sort > "$work/plan"
    while IFS=$'\t' read -r kind p a; do
        [ "$kind" != 2 ] || check_repo "${p%%/*}"
        [ "$kind" != 1 ] || [ "$(gh_name)" = Natron ] ||
            die "$p: the releases of a plug-in repository take no upstream file, only its folders (Natron's mirrors have the upstream files)"
    done < "$work/plan"
    gh_listing "$tag" "$work/listing"
    if [ -s "$work/listing.upstream" ]; then read -r cur count < <(tail -n 1 "$work/listing.upstream"); fi
    : > "$work/sent"
    # TAG holds the packages' folders: natron-sources, which prune -G keeps far below GitHub's
    # 1000 assets unless the retention fails, or a release tag's, of one commit
    n=$(cat "$work/listing.count")
    while IFS=$'\t' read -r kind p a; do
        [ "$kind" != 2 ] || on_mirror "$work/listing" "$p" || n=$((n + 1))
    done < "$work/plan"
    if [ "$n" -gt "$GH_MAX_ASSETS" ]; then
        rm -rf "$work"
        die "the release $tag would have $n assets, near GitHub's limit of 1000: check that prune -G runs, delete old folders by hand (see \"The corresponding source of the packages\" in Documentation/source/maintainers/sdk-source-mirror.rst), then run this again"
    elif [ "$n" -ge $((GH_MAX_ASSETS * 8 / 9)) ]; then
        echo "::warning::the release $tag will have $n assets (GitHub's limit is 1000; upload refuses more than $GH_MAX_ASSETS)"
    fi
    while IFS=$'\t' read -r kind p a; do
        [ -n "$a" ] || die "$p: a package's folder has no subfolder"
        if on_mirror "$work/listing" "$p"; then skip=$((skip + 1)); continue; fi
        if [ "$kind" = 2 ]; then
            t=$tag
        else
            # the newest upstream release, or a new one when it is full
            if [ -z "$cur" ] || [ "$count" -ge "$GH_MAX_ASSETS" ]; then
                cur=$GH_UPSTREAM-$(( ${cur##*-} + 1 ))
                count=0
            fi
            t=$cur
            count=$((count + 1))
        fi
        gh_ensure "$t"
        echo "$p: $t/$a"
        rc=0
        gh_put "$t" "$top/$p" "$a" || rc=$?
        # (an upstream release that other jobs filled meanwhile: the next one)
        while [ "$rc" = 2 ] && [ "$kind" = 1 ]; do
            cur=$GH_UPSTREAM-$(( ${cur##*-} + 1 )) count=1 t=$cur
            echo "$p: the release is full: $t/$a"
            gh_ensure "$t"
            rc=0
            gh_put "$t" "$top/$p" "$a" || rc=$?
        done
        case $rc in
            0) echo "$p" >> "$work/sent"; up=$((up + 1)) ;;
            3) skip=$((skip + 1)) ;;
            *) die "cannot upload $a: the release $t is full" ;;
        esac
    done < "$work/plan"
    # (what this run uploaded, against the tree: before the tree is deleted)
    if [ -s "$work/sent" ]; then
        gh_listing "$tag" "$work/listing"
        gh_verify "$work/listing" "$top" "$work/sent" > "$work/bad"
        if [ -s "$work/bad" ]; then
            cat "$work/bad" >&2
            rm -rf "$work"
            die "the GitHub copy of the files above is not what this run uploaded: delete those assets (gh release delete-asset), then run this again"
        fi
        rm -rf "$work"
        echo "uploaded $up files to GitHub ($skip already there), checked"
    else
        rm -rf "$work"
        echo "uploaded 0 files to GitHub ($skip already there)"
    fi
}

cmd_publish() {
    local natron="" opt st t=()
    OPTIND=1
    while getopts R:t:n: opt; do
        case "$opt" in R) set_repo "$OPTARG" ;; t) release_tag "$OPTARG"; t=(-t "$OPTARG") ;; n) natron=$OPTARG ;; *) die "publish: bad option" ;; esac
    done
    shift $((OPTIND - 1))
    [ -n "$natron" ] && [ $# -gt 0 ] || die "usage: publish [-R REPO] [-t TAG] -n GIT DIR..."
    st=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/source-archive.XXXXXX")
    # the staged files (GBs) also go when stage or upload fails (die exits)
    trap 'rm -rf "$st"' EXIT
    # (-q: it uploads the tree next, so no upload hint)
    cmd_stage -G -q ${t[@]+"${t[@]}"} -n "$natron" -o "$st" "$@"
    cmd_upload ${t[@]+"${t[@]}"} "$st/Third_Party/Sources"
    rm -rf "$st"
    trap - EXIT
    cmd_check -G ${t[@]+"${t[@]}"} "$@"
}

# the ISO 8601 UTC date $1 seconds since the epoch (GNU date, BSD date)
iso_date() { date -u -d "@$1" +%Y-%m-%dT%H:%M:%SZ 2> /dev/null || date -u -r "$1" +%Y-%m-%dT%H:%M:%SZ; }

# gh_prune TAG DAYS PUBLISHED_COMMIT...: prune -G
gh_prune() {
    local tag="$1" days="$2" work cutoff c what id names a
    shift 2
    [ "$tag" = "$GH_SOURCES" ] || die "prune -G: the sources of a release ($tag) are never deleted"
    for c; do [[ "$c" =~ ^[0-9a-f]{7,40}$ ]] || die "prune -G: $c is not a commit (7 to 40 hex digits)"; done
    work=$(mktemp -d)
    gh_retry release view "$tag" --json assets --jq '.assets[] | "\(.createdAt) \(.name)"' > "$work/assets" || die "cannot read the release $tag"
    cutoff=$(iso_date $(( ${SOURCE_ARCHIVE_NOW:-$(date +%s)} - days * 86400 )))
    echo "$tag: deleting the package folders uploaded before $cutoff whose commit has no package published"
    # "keep|delete <id> <asset>..." of each folder (its date: its newest asset's)
    # (only the folders of this repository's own commits: another repository's, there by mistake, is
    # never judged against this repository's published commits)
    awk -v cutoff="$cutoff" -v pub="$*" -v own="$(gh_name)" "$GH_AWK"'
        BEGIN { init(); n = split(pub, k, " ") }
        {
            p = folder_path($2)
            if (p == "") next
            id = top(p)
            # (the name exactly: the folders of openfx are not those of openfx-io)
            if (substr(id, 1, length(id) - 41) != own) next
            if ($1 > newest[id]) newest[id] = $1
            names[id] = names[id] " " $2
        }
        END {
            for (id in newest) {
                c = substr(id, length(id) - 39); keep = (newest[id] >= cutoff)
                for (i = 1; i <= n; i++) if (index(c, k[i]) == 1) keep = 1
                print (keep ? "keep" : "delete") " " id names[id]
            }
        }' "$work/assets" | sort -k2 > "$work/plan"
    rm -rf "$work/assets"
    while read -r what id names; do
        echo "$what $id"
        [ "$what" = delete ] || continue
        # shellcheck disable=SC2086 # asset names: no spaces
        for a in $names; do
            # (another job's prune may have deleted it meanwhile)
            if ! gh_retry release delete-asset "$tag" "$a" -y; then
                gh_retry release view "$tag" --json assets --jq '.assets[].name' > "$work/now" || die "cannot read the release $tag"
                ! grep -qxF -- "$a" "$work/now" || die "cannot delete $a of the release $tag"
                echo "$a: already deleted"
            fi
        done
    done < "$work/plan"
    rm -rf "$work"
}

cmd_stage() {
    local natron="" stage="" user="" listing="" opt d id ids platform m kind dest sha urls fsize name url commit f size bad=0 top r seen
    local gh=0 tag=$GH_SOURCES rsync plug=0 quiet=0
    OPTIND=1
    while getopts GqR:t:n:o:u:L: opt; do
        case "$opt" in
            G) gh=1 ;; q) quiet=1 ;; R) set_repo "$OPTARG" ;; t) release_tag "$OPTARG"; tag=$(sources_of_tag "$OPTARG") ;;
            n) natron=$OPTARG ;; o) stage=$OPTARG ;; u) user=$OPTARG ;; L) listing=$OPTARG ;; *) die "stage: bad option" ;;
        esac
    done
    shift $((OPTIND - 1))
    [ -n "$natron" ] && [ -n "$stage" ] && [ $# -gt 0 ] || die "usage: stage [-G [-q] [-R REPO] [-t TAG]] -n GIT -o STAGEDIR [-u SF_USER] [-L LISTING] DIR..."
    for d in "$@"; do
        m="$d/SOURCES-MANIFEST.txt"
        [ -f "$m" ] || die "$d has no SOURCES-MANIFEST.txt"
        if grep -q "^unmapped" "$m"; then
            grep "^unmapped" "$m" >&2
            die "$m has bundled libraries without a source (unmapped): fix collect first"
        fi
    done
    ids=$(for d in "$@"; do awk -F'\t' '$1 == "id" { print $2 }' "$d/SOURCES-MANIFEST.txt"; done | sort -u)
    [ -n "$ids" ] && [ "$(echo "$ids" | wc -l | tr -d ' ')" = 1 ] || die "the manifests are not all of one commit: $ids"
    id=$ids
    # one DIR per platform: each writes <id>/SOURCES-MANIFEST-<platform>.txt and
    # <id>-sources-<platform>.tar.xz, so a second DIR of the same platform would replace the first
    # (two bundles of one commit collected with the same -p and -a: give each its own -a label)
    seen=""
    for d in "$@"; do
        platform=$(awk -F'\t' '$1 == "platform" { print $2 }' "$d/SOURCES-MANIFEST.txt")
        [ -n "$platform" ] || die "$d/SOURCES-MANIFEST.txt has no platform line: fix collect first"
        r=$(awk -F'\t' -v p="$platform" '$1 == p { print $2; exit }' <<< "$seen")
        [ -z "$r" ] || die "$r and $d are both the source of $id for $platform: stage takes one directory per platform (collect each bundle with its own -a ARCH-LABEL)"
        seen=$seen$platform$'\t'$d$'\n'
    done
    if [ "$gh" = 1 ]; then check_repo "$id"; fi
    mkdir -p "$stage"
    top="$stage/Third_Party/Sources"
    mkdir -p "$top/$id"
    # (a plug-in repository's bundles: their folder only, no upstream file: collect -i)
    [ "${id%-*}" = Natron ] || plug=1
    if [ "$gh" = 1 ]; then gh_listing "$tag" "$stage/.listing"; else mirror_listing "$user" "$listing" "$stage/.listing"; fi
    : > "$stage/upload-upstream.txt"
    for d in "$@"; do
        m="$d/SOURCES-MANIFEST.txt"
        platform=$(awk -F'\t' '$1 == "platform" { print $2 }' "$m")
        : > "$top/$id/SOURCES-MANIFEST-$platform.txt"
        while IFS=$'\t' read -r kind dest sha urls fsize; do
            if [ "$plug" = 1 ]; then
                case $kind in file|git) tab "$kind" "$dest" "$sha" "$urls" ${fsize:+"$fsize"} >> "$top/$id/SOURCES-MANIFEST-$platform.txt" ;; esac
                continue
            fi
            case "$kind" in
                file)
                    # a file already on the mirror is the file of its name (one name, one content,
                    # resolve_dest): only one without a pinned sha256 is downloaded again, for its
                    # sha256, from the mirror first (the sha256 of the copy that users get)
                    r=$(resolve_dest "$stage/.listing" "$dest" "$sha" "$fsize")
                    if [ "$r" != "$dest" ]; then
                        echo "$dest: the mirror has another content of that name (replaced upstream): this one goes to $r"
                        dest=$r
                    fi
                    # (GitHub gives the sha256 of its copies: an unpinned file there is not downloaded)
                    if [ "$sha" = - ] && on_mirror "$stage/.listing" "$dest"; then
                        r=$(mirror_sha "$stage/.listing" "$dest")
                        [ -z "$r" ] || [ "$r" = - ] || sha=$r
                    fi
                    # the same name with another content in another manifest of this run (e.g. the
                    # two macOS architectures, built from distfiles fetched at different times)
                    if [ "$sha" != - ] && [ -s "$top/$dest" ] && [ "$(sha256 "$top/$dest")" != "$sha" ]; then
                        r=$(sha_dest "$dest" "$sha")
                        echo "$dest: another manifest has another content of that name: this one goes to $r"
                        dest=$r
                    fi
                    if ! on_mirror "$stage/.listing" "$dest" || [ "$sha" = - ]; then
                        f="$top/$dest"
                        if [ ! -s "$f" ]; then
                            if on_mirror "$stage/.listing" "$dest"; then
                                # shellcheck disable=SC2086,SC2046
                                fetch "$f" "$sha" "$SF_DOWNLOAD/$dest" $urls $(macports_url "$dest")
                            else
                                # shellcheck disable=SC2086,SC2046
                                fetch "$f" "$sha" $urls "$SF_DOWNLOAD/$dest" $(macports_url "$dest")
                            fi || {
                                if [ "$sha" = - ]; then
                                    echo "Error: cannot download $dest" >&2
                                else
                                    echo "Error: cannot download $dest with sha256 $sha from any of its URLs" >&2
                                fi
                                bad=1; continue
                            }
                        fi
                        if [ "$sha" != - ] && [ "$(sha256 "$f")" != "$sha" ]; then
                            echo "Error: $dest: sha256 $(sha256 "$f"), expected $sha" >&2
                            rm -f "$f"; bad=1; continue
                        fi
                        sha=$(sha256 "$f")
                        on_mirror "$stage/.listing" "$dest" || echo "$dest" >> "$stage/upload-upstream.txt"
                    fi
                    tab file "$dest" "$sha" "$urls" ${fsize:+"$fsize"} >> "$top/$id/SOURCES-MANIFEST-$platform.txt"
                    ;;
                git)
                    name=$dest url=$sha commit=$urls
                    dest="git/$name-$commit.tar.xz"
                    if ! on_mirror "$stage/.listing" "$dest"; then
                        [ -s "$top/$dest" ] || git_archive "$name" "$url" "$commit" "$top/$dest" "$dest"
                        echo "$dest" >> "$stage/upload-upstream.txt"
                    fi
                    tab git "$name" "$url" "$commit" "$dest" >> "$top/$id/SOURCES-MANIFEST-$platform.txt"
                    ;;
                \#*|"") ;;
                *) tab "$kind" "$dest" "$sha" "$urls" >> "$top/$id/SOURCES-MANIFEST-$platform.txt" ;;
            esac
        done < "$m"
        (cd "$d" && tar -cf - .) | xz -6 > "$top/$id/$id-sources-$platform.tar.xz"
    done
    # (the tree of a commit that the mirror has already)
    if [ ! -s "$top/$id/$id-src.tar.xz" ] && ! on_mirror "$stage/.listing" "$id/$id-src.tar.xz"; then
        git_archive "$id" "$natron" "${id##*-}" "$top/$id/$id-src.tar.xz"
    fi
    sort -u -o "$stage/upload-upstream.txt" "$stage/upload-upstream.txt"
    while IFS= read -r f; do
        size=$(filesize "$f")
        if [ "$gh" = 0 ] && [ "$size" -ge "$MAX_SIZE" ]; then
            echo "Error: $f is $size bytes, at or over SourceForge's 10 GB limit: split it" >&2
            bad=1
        elif [ "$gh" = 1 ] && [ "$size" -ge "$GH_MAX_BYTES" ]; then
            echo "Error: $f is $size bytes, at or over GitHub's 2 GiB limit per asset: split it" >&2
            bad=1
        fi
    done < <(find "$top" -type f)
    rm -f "$stage"/.listing*
    [ "$bad" = 0 ] || die "staging failed (see above): nothing to upload"
    if [ "$gh" = 1 ]; then
        [ "$quiet" = 1 ] || echo "Staged in $stage what GitHub lacks. Upload it with: $0 upload ${GH_REPO:+-R $GH_REPO }${GH_RELEASE_TAG:+-t $GH_RELEASE_TAG }$top"
        return
    fi
    rsync=$(upload_rsync)
    # (no --mkpath, which SourceForge refuses too: --files-from creates the folders of its paths)
    cat <<EOT
Staged in $stage. Upload it (rsync --ignore-existing never replaces a file of the mirror), then
check it:

  $rsync -av --ignore-existing --files-from=$stage/upload-upstream.txt $top/ ${user:-<user>}@$SF_HOST:$SF_DIR/
  $rsync -av --ignore-existing $top/$id ${user:-<user>}@$SF_HOST:$SF_DIR/
  $0 check -u ${user:-<user>} $*
EOT
}

# natron_upstream_listing OUT FILES: the upstream files of Natron's GitHub releases (its
# natron-sources-upstream-<N>, read only), as gh_listing writes them, where check -G looks for the
# upstream files of a plug-in repository's bundles (FILES: their mirrored_files lines); GH_REPO and
# GH_SEEN stay those of the plug-in repository. A file of FILES that they lack but SourceForge has
# (sf_lookup) is added to OUT, and one warning gives their number: the bundle's source is available
# on one of Natron's mirrors, which GPL-3.0 section 6(d) asks for. OUT.sfonly: those files;
# OUT.unchecked: those that SourceForge refused or that were not asked for, which stay missing, as
# does a file on neither mirror
natron_upstream_listing() {
    local seen=$GH_SEEN kind dest sha urls size st path note n
    GH_REPO=NatronGitHub/Natron gh_listing - "$1"
    GH_SEEN=$seen
    while IFS=$'\t' read -r kind dest sha urls size; do
        dest=$(resolve_dest "$1" "$dest" "$sha" "$size")
        on_mirror "$1" "$dest" || tab "$dest" "${size:--}"
    done < "$2" | sort -u > "$1.gap"
    : > "$1.sfonly"; : > "$1.unchecked"
    if [ -s "$1.gap" ]; then
        cut -f1 "$1.gap" > "$1.paths"
        sf_lookup "$1.paths" "$2" > "$1.heads" || true
        while IFS=$'\t' read -r st size path note; do
            case $st in
                ok)
                    # (SourceForge's size, else the manifest's for the file's name or its
                    # sha256-<sha256>/ path: check compares it with the manifest)
                    [ "$size" != - ] || size=$(awk -F'\t' -v p="$path" '{ q = $2; n = q; sub(/.*\//, "", n); d = substr(q, 1, length(q) - length(n))
                        } $2 == p || d "sha256-" $3 "/" n == p { print $5; exit }' "$2")
                    [ "$size" != - ] && [ -n "$size" ] || size=0
                    echo "$size $path" >> "$1"
                    tab "$path" - >> "$1.sha" ;;
                error|unchecked) echo "$path" >> "$1.unchecked" ;;
            esac
        done < "$1.heads"
        # (on SourceForge only: those found, but not a name whose content is at its sha256 path)
        awk -F'\t' 'NR == FNR { if ($4 != "-") { split($4, a, " "); skip[a[2]] = 1 } next }
            $1 == "ok" && !($3 in skip) { print $3 }' "$1.heads" "$1.heads" > "$1.sfonly"
        n=$(grep -c '^unchecked' "$1.heads" || true)
        if grep -q '^error' "$1.heads"; then
            echo "upstream files that SourceForge refused: $(grep -c '^error' "$1.heads"); not checked on it: $n; they count as missing" >&2
        fi
    fi
    if [ -s "$1.sfonly" ]; then
        # (one annotation on GitHub; the full list in the log)
        n=$(wc -l < "$1.sfonly" | tr -d ' ')
        echo "$([ "${GITHUB_ACTIONS:-}" = true ] && echo ::warning:: || echo "Warning: ")upstream files on SourceForge only, not on NatronGitHub/Natron's releases: $n ($(head -n 3 "$1.sfonly" | paste -sd ' ' -)$([ "$n" -le 3 ] || echo " ..."))" >&2
        sed 's/^/on SourceForge only: /' "$1.sfonly" >&2
    fi
}

cmd_check() {
    local user="" listing="" opt d dest id platform work kind a b c size sha gh=0 tag=$GH_SOURCES where="the mirror" m
    local plug=0 natron=0 up l uwhere w f sfonly=0
    OPTIND=1
    while getopts GR:t:u:L: opt; do
        case "$opt" in G) gh=1 where=GitHub ;; R) set_repo "$OPTARG" ;; t) release_tag "$OPTARG"; tag=$(sources_of_tag "$OPTARG") ;; u) user=$OPTARG ;; L) listing=$OPTARG ;; *) die "check: bad option" ;; esac
    done
    shift $((OPTIND - 1))
    [ $# -gt 0 ] || die "usage: check [-G [-R REPO] [-t TAG]] [-u SF_USER] [-L LISTING] DIR..."
    work=$(mktemp -d)
    if [ "$gh" = 1 ]; then gh_listing "$tag" "$work/listing"; else mirror_listing "$user" "$listing" "$work/listing"; fi
    : > "$work/plugin"
    for d in "$@"; do
        id=$(awk -F'\t' '$1 == "id" { print $2 }' "$d/SOURCES-MANIFEST.txt")
        if [ "${id%-*}" = Natron ]; then natron=1; else plug=1; mirrored_files "$d/SOURCES-MANIFEST.txt" >> "$work/plugin"; fi
    done
    # (a plug-in repository's bundle: its folder on its own repository's releases, its upstream
    # files on Natron's: on SourceForge, the same tree)
    up=$work/listing uwhere=$where
    if [ "$plug" = 1 ] && [ "$gh" = 1 ]; then
        up=$work/natron uwhere="GitHub (NatronGitHub/Natron)"
        natron_upstream_listing "$up" "$work/plugin"
        sfonly=$(wc -l < "$up.sfonly" | tr -d ' ')
    fi
    for d in "$@"; do
        id=$(awk -F'\t' '$1 == "id" { print $2 }' "$d/SOURCES-MANIFEST.txt")
        m=$d/SOURCES-MANIFEST.txt l=$work/listing
        if [ "${id%-*}" != Natron ]; then
            # (its git sources and the files of plugin_urls are at their URLs)
            mirrored_files "$m" > "$work/m"
            m=$work/m l=$up
        fi
        platform=$(awk -F'\t' '$1 == "platform" { print $2 }' "$d/SOURCES-MANIFEST.txt")
        {
            while IFS=$'\t' read -r kind dest a b size; do
                case "$kind" in
                    file) tab "$l" "$(resolve_dest "$l" "$dest" "$a" "$size")" "${size:--}" "$a" ;;
                    git) tab "$l" "git/$dest-$b.tar.xz" - - ;;
                esac
            done < "$m"
            for f in "$id/$id-src.tar.xz" "$id/$id-sources-$platform.tar.xz" "$id/SOURCES-MANIFEST-$platform.txt"; do tab "$work/listing" "$f" - -; done
        } | while IFS=$'\t' read -r l dest size sha; do
            # (an upstream file that Natron's GitHub releases lack was looked for on SourceForge)
            if [ "$l" = "$work/listing" ]; then w=$where
            elif [ -s "$up.sfonly" ] && grep -qxF -- "$dest" "$up.sfonly"; then w=SourceForge
            else w=$uwhere
            fi
            if ! on_mirror "$l" "$dest"; then
                if [ "$l" = "$work/listing" ]; then echo "missing on $w: $dest"
                elif [ -s "$up.unchecked" ] && grep -qxF -- "$dest" "$up.unchecked"; then echo "missing on $w, and not checked on SourceForge: $dest"
                else echo "missing on Natron's mirrors (NatronGitHub/Natron's releases and SourceForge): $dest"
                fi
            elif [ "$size" != - ] && [ "$(mirror_size "$l" "$dest")" != "$size" ]; then
                echo "another size on $w: $dest ($(mirror_size "$l" "$dest") bytes, the manifest gives $size)"
            elif [ "$sha" != - ] && c=$(mirror_sha "$l" "$dest") && [ -n "$c" ] && [ "$c" != - ] && [ "$c" != "$sha" ]; then
                echo "another content on $w: $dest (sha256 $c, the manifest gives $sha)"
            fi
        done
    done > "$work/missing"
    rm -rf "$work"/listing* "$work"/natron* "$work/m" "$work/plugin"
    if [ -s "$work/missing" ]; then
        cat "$work/missing" >&2
        rm -rf "$work"
        exit 1
    fi
    rm -rf "$work"
    if [ "$plug" = 0 ]; then echo "every source of the manifests is on $where"
    else
        [ "$natron" = 0 ] || echo "every source of the Natron manifests is on $where"
        if [ "$sfonly" != 0 ]; then uwhere="$uwhere, or for $sfonly of them on SourceForge only"; fi
        echo "the folders of the plug-in bundles are on $where, and the upstream files that Natron's mirrors keep for them on $uwhere (their git sources and the files of plugin_urls, at their URLs, were not checked)"
    fi
}

# sf_heads N: for each path of the standard input, "ok<TAB><size><TAB><path>" if SourceForge has
# the file (SF_DOWNLOAD/<path>, over HTTPS: a HEAD request, N at a time; size "-" if the last
# response gives none), "missing<TAB>-<TAB><path>" if it hasn't (HTTP 404 or 410; a file:// path
# that doesn't exist), else "error<TAB><why><TAB><path>" (a server or network error on each of 4
# attempts, SF_RETRY seconds apart). By the final HTTP code, not curl's exit status: with --retry,
# Apple's curl 8.14.1 exits 0 on an HTTP 404 and on a failed connection (fetch); so the attempts
# are the script's, without curl's --retry and -f, and the exit status counts only for code 000
SF_RETRY=${SOURCE_ARCHIVE_SF_RETRY:-10}
sf_heads() {
    # shellcheck disable=SC2016 # (the sh -c script's own variables)
    tr '\n' '\0' | xargs -0 -r -n 1 -P "$1" sh -c '
        i=1
        while :; do
            h=$(curl -sIL --connect-timeout 30 --max-time 120 -w "code=%{http_code}\n" "$0/$2" 2> /dev/null) && rc=0 || rc=$?
            code=$(printf "%s\n" "$h" | sed -n "s/^code=//p" | tail -n 1)
            # (the Content-Length of the last response: each redirect has its own headers)
            size=$(printf "%s\n" "$h" | tr -d "\r" | awk "toupper(\$1) ~ /^HTTP\\// { s = \"\" } tolower(\$1) == \"content-length:\" { s = \$2 } END { print s }" | tr -dc 0-9)
            case "$code:$rc" in
                2??:*|000:0) printf "ok\t%s\t%s\n" "${size:--}" "$2"; exit 0 ;;
                404:*|410:*|000:37) printf "missing\t-\t%s\n" "$2"; exit 0 ;;
                000:*) why="curl exit status $rc" ;;
                429:*|5??:*) why="HTTP $code" ;;
                *) printf "error\tHTTP %s\t%s\n" "$code" "$2"; exit 0 ;;
            esac
            [ "$i" -lt 4 ] || { printf "error\t%s\t%s\n" "$why" "$2"; exit 0; }
            i=$((i + 1))
            sleep "$1"
        done' "$SF_DOWNLOAD" "$SF_RETRY"
}

# sf_lookup PATHS FILE_LINES: sf_heads for each path of the file PATHS, in the order that
# SourceForge tolerates: the first path alone (if SourceForge refuses it, the others are not
# asked for), then 4 at a time, then one at a time, in path order, those that it refused (its HTTP
# 503 when it is busy outlasts the attempts), until one is refused again: the rest are not asked
# for. For a file that SourceForge has with another size than a "file" line of FILE_LINES
# (mirrored_files) gives with its sha256, its sha256-<sha256>/ path too (resolve_dest). Prints, in
# path order, "<status><TAB><size or why><TAB><path><TAB><note>": the status of sf_heads, or
# "unchecked" for a path not asked for; the note ("-" if none) of a sha256-<sha256>/ path says why
# it was asked for
sf_lookup() {
    local work path r stop=0 st size sha want
    work=$(mktemp -d)
    LC_ALL=C sort -u "$1" > "$work/paths"
    head -n 1 "$work/paths" | sf_heads 1 > "$work/heads"
    if grep -q '^error' "$work/heads"; then
        tail -n +2 "$work/paths" | awk '{ print "unchecked\t-\t" $0 }' >> "$work/heads"
    else
        tail -n +2 "$work/paths" | sf_heads 4 > "$work/heads4"
        grep -v '^error' "$work/heads4" >> "$work/heads" || true
        grep '^error' "$work/heads4" | cut -f3 | LC_ALL=C sort > "$work/again" || true
        while IFS= read -r path; do
            if [ "$stop" = 1 ]; then printf 'unchecked\t-\t%s\n' "$path"; continue; fi
            r=$(sf_heads 1 <<< "$path")
            echo "$r"
            case $r in error*) stop=1 ;; esac
        done < "$work/again" >> "$work/heads"
    fi
    while IFS=$'\t' read -r st size path; do
        printf '%s\t%s\t%s\t-\n' "$st" "$size" "$path"
        [ "$st" = ok ] && [ "$size" != - ] || continue
        # (another content of that name: the one of the manifest is at its sha256-<sha256>/ path)
        while IFS=$'\t' read -r sha want; do
            [ -n "$want" ] && [ "$sha" != - ] && [ "$size" != "$want" ] || continue
            printf '%s\tits %s has %s bytes, the manifest gives %s\n' "$(sf_heads 1 <<< "$(sha_dest "$path" "$sha")")" "$path" "$size" "$want"
        done < <(awk -F'\t' -v p="$path" '$2 == p { print $3 "\t" $5 }' "$2" | sort -u)
    done < "$work/heads" | LC_ALL=C sort -s -t $'\t' -k3,3
    rm -rf "$work"
}

# staged_plugin FILE_LINES: fails unless SourceForge has each upstream file of the "file" lines
# (mirrored_files of the plug-in bundles' manifests): by its name, or at its sha256-<sha256>/ path
# if the manifest gives its sha256 and a size that the file of its name doesn't have (sf_lookup).
# A missing file and a refused request are reported apart
staged_plugin() {
    local work st size path note missing=0 err=0 n left
    work=$(mktemp -d)
    awk -F'\t' '{ print $2 }' "$1" | sort -u > "$work/paths"
    n=$(wc -l < "$work/paths" | tr -d ' ')
    sf_lookup "$work/paths" "$1" > "$work/heads"
    if ! grep -q -e '^ok' -e '^missing' "$work/heads"; then
        echo "cannot read from SourceForge ($(grep '^error' "$work/heads" | head -n 1 | cut -f2)): $SF_DOWNLOAD/$(grep '^error' "$work/heads" | head -n 1 | cut -f3); none of the $n upstream files of the plug-in bundles was checked: run this again" >&2
        rm -rf "$work"
        return 1
    fi
    left=$(grep -c '^unchecked' "$work/heads" || true)
    while IFS=$'\t' read -r st size path note; do
        if [ "$note" = - ]; then note=""; else note=" ($note)"; fi
        case $st in
            missing) echo "not on Natron's mirror: $path$note" >&2; missing=1 ;;
            error) echo "cannot read from SourceForge ($size): $path" >&2; err=1 ;;
        esac
    done < "$work/heads"
    rm -rf "$work"
    [ "$missing" = 0 ] ||
        echo "upload the plug-in bundles' upstream files above to Natron's mirrors (\"The plug-in repositories' bundles\" in Documentation/source/maintainers/sdk-source-mirror.rst)" >&2
    if [ "$err" = 1 ] && [ "$left" -gt 0 ]; then
        echo "SourceForge refused the requests above, and $left more upstream files were not checked: run this again" >&2
    elif [ "$err" = 1 ]; then
        echo "SourceForge refused the requests above: run this again" >&2
    fi
    [ "$missing" = 0 ] && [ "$err" = 0 ] || return 1
    echo "Natron's mirror has the $n upstream files of the plug-in bundles (their folders, uploaded with them, are not checked: check does it after the upload)"
}

cmd_staged() {
    local d id platform url work bad=0 natron=0 plug=0 pbad=0
    [ $# -gt 0 ] || die "usage: staged DIR..."
    work=$(mktemp -d)
    : > "$work/plugin"; : > "$work/folders"
    for d in "$@"; do
        [ -f "$d/SOURCES-MANIFEST.txt" ] || { rm -rf "$work"; die "$d has no SOURCES-MANIFEST.txt"; }
        id=$(awk -F'\t' '$1 == "id" { print $2 }' "$d/SOURCES-MANIFEST.txt")
        # (a plug-in repository's bundle, before its folder is uploaded: its upstream files on
        # Natron's mirror)
        if [ "${id%-*}" != Natron ]; then
            mirrored_files "$d/SOURCES-MANIFEST.txt" >> "$work/plugin"
            echo "$id/SOURCES-MANIFEST-$(awk -F'\t' '$1 == "platform" { print $2 }' "$d/SOURCES-MANIFEST.txt").txt" >> "$work/folders"
            plug=1
            continue
        fi
        natron=1
        platform=$(awk -F'\t' '$1 == "platform" { print $2 }' "$d/SOURCES-MANIFEST.txt")
        url="$SF_DOWNLOAD/$id/SOURCES-MANIFEST-$platform.txt"
        if ! fetch "$work/remote" - "$url"; then
            echo "not staged: $url can't be downloaded (the source of $id for $platform isn't on SourceForge yet, or SourceForge is unreachable)" >&2
            bad=1
            continue
        fi
        # what DIR lists that the mirror's manifest doesn't
        awk -F'\t' 'NR == FNR {
                if ($1 == "file") { sha[$3] = 1; name[$2] = 1 }
                if ($1 == "git") git[$2 "\t" $4] = 1
                next
            }
            $1 == "file" && !($3 != "-" ? ($3 in sha) : ($2 in name)) { print "not on the mirror: " $2 }
            $1 == "git" && !(($2 "\t" $4) in git) { print "not on the mirror: git " $2 " " $4 }' \
            "$work/remote" "$d/SOURCES-MANIFEST.txt" > "$work/missing"
        if [ -s "$work/missing" ]; then
            echo "staged for another source list: $url lacks:" >&2
            cat "$work/missing" >&2
            bad=1
        fi
        rm -f "$work/remote"
    done
    if [ -s "$work/plugin" ]; then
        staged_plugin "$work/plugin" || pbad=1
    elif [ "$plug" = 1 ]; then
        echo "the plug-in bundles have no upstream file that Natron's mirrors keep (their git sources and the files of plugin_urls are at their URLs)"
    fi
    # (a plug-in bundle's folder: said, never a failure; right after collect it isn't there yet,
    # and the plug-in repository's publish and the maintainer's stage upload it)
    if [ -s "$work/folders" ]; then
        sort -u "$work/folders" | sf_heads 1 | while IFS=$'\t' read -r st a d; do
            case $st in
                ok) echo "the plug-in folder's $d is on SourceForge" ;;
                missing) echo "the plug-in folder's $d is not on SourceForge yet (the plug-in repository's publish and the maintainer's stage upload the folder; not checked here)" ;;
                *) echo "the plug-in folder's $d: cannot read from SourceForge ($a; not checked here)" ;;
            esac
        done
    fi
    rm -rf "$work"
    [ "$bad" = 0 ] || die "stage and upload the source first (sdk-source-mirror.rst), then run this again"
    [ "$pbad" = 0 ] || exit 1
    [ "$natron" = 0 ] || echo "the mirror has the source of every Natron manifest"
}

cmd_prune() {
    local user="" listing="" opt work dir c p keep gh=0 tag=$GH_SOURCES days=30
    OPTIND=1
    while getopts GR:t:d:u:L: opt; do
        case "$opt" in
            G) gh=1 ;; R) set_repo "$OPTARG" ;; t) release_tag "$OPTARG"; tag=$(sources_of_tag "$OPTARG") ;; d) days=$OPTARG ;; u) user=$OPTARG ;; L) listing=$OPTARG ;; *) die "prune: bad option" ;;
        esac
    done
    shift $((OPTIND - 1))
    [ $# -gt 0 ] || die "usage: prune [-G [-R REPO] [-d DAYS]] [-u SF_USER] [-L LISTING] PUBLISHED_COMMIT... (all of them: none means delete everything)"
    if [ "$gh" = 1 ]; then gh_prune "$tag" "$days" "$@"; return; fi
    work=$(mktemp -d)
    mirror_listing "$user" "$listing" "$work/listing"
    # the folders of Natron's commits, and of the plug-in repositories' (<repo>-<commit>, collect -i)
    # that have a manifest: never another folder of the same form, such as an upstream file's
    { sed -n 's|^[0-9]* \(Natron-[0-9a-f]*\)/.*|\1|p' "$work/listing"
      sed -n -E 's|^[0-9]+ ([A-Za-z][A-Za-z0-9._+-]*-[0-9a-f]{40})/SOURCES-MANIFEST-[^/]*\.txt$|\1|p' "$work/listing"; } |
        sort -u > "$work/dirs"
    : > "$work/kept"
    echo "# the Natron-<commit> and <repo>-<commit> folders without any package left on GitHub (check before running):"
    while read -r dir; do
        c=${dir##*-}
        keep=0
        for p in "$@"; do
            case "$c" in "$p"*) keep=1 ;; esac
        done
        if [ "$keep" = 1 ]; then
            echo "$dir" >> "$work/kept"
        else
            # (the name as a string, not a regular expression)
            awk -v d="$dir/" -v top="$SF_DIR/" '{ sub(/^[0-9]+ /, "") } index($0, d) == 1 { print "rm " top $0 }' "$work/listing"
            echo "rmdir $SF_DIR/$dir"
        fi
    done < "$work/dirs"
    rm -rf "$work"
}

# published [-R REPO]: the commits of the bundles that a plug-in repository publishes (prune -G's
# PUBLISHED_COMMITs), one per line
cmd_published() {
    local opt work t draft f c
    OPTIND=1
    while getopts R: opt; do
        case "$opt" in R) set_repo "$OPTARG" ;; *) die "published: bad option" ;; esac
    done
    shift $((OPTIND - 1))
    [ $# -eq 0 ] || die "usage: published [-R REPO]"
    work=$(mktemp -d)
    gh_retry release list --limit 1000 --json tagName,isDraft --jq '.[] | "\(.tagName) \(.isDraft)"' > "$work/tags" ||
        { rm -rf "$work"; die "cannot list the releases${GH_REPO:+ of $GH_REPO}"; }
    while read -r t draft; do
        # (the releases of the sources hold no bundle)
        case $t in "$GH_SOURCES"|"$GH_UPSTREAM"-*|"$(sources_of_tag '')"*) continue ;; esac
        # (a draft's tag may not exist yet)
        if [ "$draft" != true ]; then
            gh_retry api "repos/{owner}/{repo}/commits/$t" --jq .sha || { rm -rf "$work"; die "cannot read the commit of the tag $t"; }
        fi
        gh_retry release view "$t" --json assets --jq '.assets[].name' > "$work/assets" || { rm -rf "$work"; die "cannot read the release $t"; }
        # the dated builds, <prefix><YYYYMMDD>-<sha><suffix>
        sed -E -n 's/.*-[0-9]{8}-([0-9a-f]{7,40})([.-].*)?$/\1/p' "$work/assets"
        sed -n 's/\.SOURCES\.txt$//p' "$work/assets" > "$work/builds"
        # an archive that no <build>.SOURCES.txt covers (its name without its extension is
        # <build>, or <build>-<part> where <part> is not a date): listed, not an error
        sed -n -E 's/\.(zip|tar\.gz|tar\.xz|7z|dmg)$//p' "$work/assets" | while read -r a; do
            awk -v a="$a" '$0 == a || (index(a, $0 "-") == 1 && substr(a, length($0) + 2) !~ /^[0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]/) { found = 1 }
                END { exit !found }' "$work/builds" ||
                echo "$([ "${GITHUB_ACTIONS:-}" = true ] && echo ::warning:: || echo "Warning: ")${GH_REPO:-}${GH_REPO:+ }$t: $a has no SOURCES.txt" >&2
        done
        [ -s "$work/builds" ] || continue
        rm -rf "$work/dl"
        gh_retry release download "$t" -p '*.SOURCES.txt' -D "$work/dl" > /dev/null || { rm -rf "$work"; die "cannot download the SOURCES.txt of the release $t"; }
        for f in "$work/dl"/*.SOURCES.txt; do
            c=$(sed -n -E '1s/.*, commit ([0-9a-f]{40}), .*/\1/p' "$f")
            [ -n "$c" ] || { rm -rf "$work"; die "$t: ${f##*/} gives no commit"; }
            echo "$c"
        done
    done < "$work/tags" > "$work/commits"
    sort -u "$work/commits"
    rm -rf "$work"
}

# sources-release TAG: prints the release of the packages' folders of the release tag TAG
cmd_sources_release() {
    [ $# -eq 1 ] || die "usage: sources-release TAG"
    release_tag "$1"
    sources_of_tag "$1"
}

# create-sources-release TAG: creates the release of TAG's sources, a pre-release at TAG's commit
cmd_create_sources_release() {
    local rel commit notes
    [ $# -eq 1 ] || die "usage: create-sources-release TAG"
    release_tag "$1"
    rel=$(sources_of_tag "$1")
    if gh_retry release view "$rel" > /dev/null 2>&1; then echo "$rel: already there"; return 0; fi
    commit=$(gh_retry api "repos/{owner}/{repo}/commits/$1" --jq .sha) ||
        die "no tag $1${GH_REPO:+ on $GH_REPO}: tag the release first"
    [[ "$commit" =~ ^[0-9a-f]{40}$ ]] || die "the commit of $1 is not a commit: $commit"
    notes="The corresponding source of the packages of Natron $1 ($GH_FILES/tag/$1): for its commit, Natron-<commit>-src.tar.xz, and Natron-<commit>-sources-<platform>.tar.xz and Natron-<commit>-SOURCES-MANIFEST-<platform>.txt for each platform, uploaded before the packages and never deleted. The upstream files that the manifests list are on the $GH_UPSTREAM-<N> releases. A copy of the folder Natron-$commit/ of $SF_FILES/. A pre-release only so that it is never the latest release: download Natron from $GH_FILES/tag/$1."
    gh_retry release create "$rel" --prerelease --target "$commit" --title "$rel" --notes "$notes" > /dev/null ||
        gh_retry release view "$rel" > /dev/null 2>&1 || # (unless someone created it meanwhile)
        die "cannot create the release $rel at $commit, the commit of $1: run this with gh logged in as a maintainer (GitHub refuses a tag at an older commit to CI's GITHUB_TOKEN, HTTP 403, once a workflow file changed since)"
    echo "$rel: created at $commit, the commit of $1"
}

case "${1:-}" in
    collect|stage|upload|publish|check|staged|prune|published) c=$1; shift; "cmd_$c" "$@" ;;
    sources-release) shift; cmd_sources_release "$@" ;;
    create-sources-release) shift; cmd_create_sources_release "$@" ;;
    *) sed -n '/^# Commands:/,/^# Tested by/p' "$0" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
