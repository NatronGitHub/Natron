.. _maint-sdk-source-mirror:

The SDK Source Mirror on SourceForge
====================================

The Linux SDK (``tools/jenkins/include/scripts/build-Linux-sdk.sh`` and the
package scripts in ``tools/jenkins/include/scripts/pkg/``) downloads the source
tarball of every library it builds. Natron keeps a copy of these tarballs on
SourceForge, so that the SDK can still be built when a project's site is down,
moves its files, or removes an old release. This chapter explains how the
mirror is used and how to keep it up to date. Updating it is part of every SDK
version bump.

How the SDK uses the mirror
---------------------------

``THIRD_PARTY_SRC_URL`` in ``tools/jenkins/sdk-common.sh`` points to the mirror:
https://sourceforge.net/projects/natron/files/Third_Party/Sources.

Each package script calls ``download`` (with the project's own download URL,
the *master site*), ``download_github`` (which builds the URL of the GitHub
archive of a tag) or ``download_urls`` (several URLs of the same file, e.g.
the project's site and Debian's archive, tried in order), with the file name
and its sha256, pinned in the script. These functions try the master site (or
the URLs) first and the mirror only if they all fail. A file whose sha256 differs from the
pinned one is deleted and counts as a failed download. The SDK build therefore
doesn't depend on the mirror while the master sites work, and a wrong file on
the mirror can't get into the SDK. At the end, ``build-Linux-sdk.sh`` lists
the files that came from the mirror and their master URLs (the first URL
given to ``download_urls``): fix these URLs in the package scripts. A file
that came from a second URL of ``download_urls`` isn't listed.

A few downloads still have no pinned sha256 (an empty third argument, e.g. in
packages that the SDK doesn't build by default): they accept any file. Add a
pin before relying on the mirror for them.

The SDK scripts of older releases (RB-2.5 and the tags up to 2.5.x) work the
other way round: they take each file **from the mirror first**, without any
sha256 check, and use the master site only when the mirror lacks the file.
For those builds the mirror copy is exactly what gets compiled. This is why
files on the mirror must never be replaced, and why deletions need care.

Sources fetched with ``git clone`` (checked against a pinned commit) and the
Python packages installed with ``pip`` don't go through the mirror.

Where the files are, and who can change them
--------------------------------------------

- Public listing: https://sourceforge.net/projects/natron/files/Third_Party/Sources/
- Download URL of a file:
  ``https://downloads.sourceforge.net/project/natron/Third_Party/Sources/<file>``
- Upload location: ``/home/frs/project/natron/Third_Party/Sources/`` on
  ``frs.sourceforge.net``, through SFTP or rsync over SSH (see
  `Release Files for Download <https://sourceforge.net/p/forge/documentation/Release%20Files%20for%20Download/>`_).

Uploads need a SourceForge account that is an admin of the ``natron`` project
or has its *release technician* permission. Use an SSH key registered in that
account's settings (`SSH Keys <https://sourceforge.net/p/forge/documentation/SSH%20Keys/>`_)
rather than the account password.
The account name is the SSH user, e.g. ``<user>@frs.sourceforge.net``. Check
the host key fingerprint of ``frs.sourceforge.net`` against
`SSH Key Fingerprints <https://sourceforge.net/p/forge/documentation/SSH%20Key%20Fingerprints/>`_
before you accept it. Never put the key or a password in a script or
in the repository.

Rules
-----

- **Upload only files downloaded from the project's own site**, never from
  another mirror or a distribution, and only after checking their sha256
  against the value pinned in the package script. The one exception is the
  archives that Natron makes itself (below). Never upload a file whose
  sha256 doesn't match: report it instead (the pin or the master site is
  wrong).
- **One name, one content.** Never replace a file on the mirror with a
  different file of the same name: the 2.5.x SDK scripts would compile the
  new file unchecked (see above), and scripts that pin the old sha256 would no
  longer find a valid copy. If a package changes the file
  it downloads (e.g. from a release tarball to a GitHub archive of the same
  version), give the new file a different name in the package script.
- **Delete only after approval.** The mirror also serves the SDK scripts of
  released versions. Space on SourceForge is limited, so remove files that no
  maintained branch and no released tag uses, but only from a list that the
  maintainer has approved.
- **Never delete a source before its binaries.** The source of a package
  stays on the mirror as long as the package (or an SDK built from the same
  sources) is distributed: no file that the manifest of a kept
  ``Natron-<commit>`` or ``<repo>-<commit>`` folder lists may be on a deletion
  list, nor an upstream file that a published plug-in bundle points to on
  the mirror (see "The corresponding source of the packages" and "The
  plug-in repositories' bundles" below).
- **No GPL-2.0-only or LGPL-2.1-only library without its source next to the
  binaries.** The source on SourceForge is enough because the packages are
  conveyed under GPL-3.0 (see below). A library under GPL-2.0 only, or under
  LGPL-2.1 only and not conveyed under the GPL, would need its source on the
  server of the binaries (GitHub) instead: don't add one without it. The
  LGPL-2.1-only libraries of the packages, mpg123 and Cairo, are conveyed
  under GPL-3.0 (LGPL-2.1 section 3), as the rest of the package, and their
  lines in ``tools/license/components/README.md`` say so: give a new one the
  same line, with ``LICENSE-GPL-3.0.txt`` among its licence files in
  ``tools/license/bundled-libraries.txt``.

Archives that Natron makes
--------------------------

librsvg's release tarballs don't contain the Rust crates that its
``Cargo.lock`` names: cargo would download them from crates.io during the
build. They are compiled into the library, so they are part of its source.
Natron keeps them in an archive of its own,
``librsvg-<version>-vendor.tar.xz``, which the mirror holds like the
tarballs: the Linux SDK (``pkg/librsvg.sh``), the MacPorts overlay's
``graphics/librsvg`` and the Windows package ``mingw-w64-librsvg`` all
download it, check its sha256, and build offline, with the archive as their
only crate source. The mirror is its only site (``download_urls`` with no
URL), so it must be on the mirror before an SDK build needs it, and the
source manifests list it with the other sources. A SourceForge outage
therefore delays the SDK builds until it ends.

``tools/license/cargo-vendor-archive.sh create`` makes it from the release
tarball (``cargo vendor`` of its ``Cargo.lock``, and of the ``Cargo.lock``
that MSYS2's PKGBUILD makes with ``cargo update``, which the archive also
holds; ``pkg/librsvg.sh`` gives the command and the versions of cargo, GNU
tar and xz it was made with). The same crates and the same tools give the
same file. So, before it is uploaded, a second person makes it again with
the same command in the Linux SDK image that ``tools/sdk-pins.txt`` pins,
and compares its sha256 with the one that the package scripts pin: that
comparison is what shows that its crates are crates.io's.
``cargo-vendor-archive.sh check`` can't show it: it checks that the archive
is complete and agrees with the ``Cargo.lock`` files, with the checksums
that the archive itself records. The second run can differ for one reason:
the ``cargo update`` of MSYS2's ``Cargo.lock`` takes the newest releases of
the crates it adds, and one of them may have a newer release by then. Then
check the crates themselves: in the extracted release tarball, run
``cargo vendor --locked --versioned-dirs DIR`` into a new directory, copy
the archive's ``Cargo.lock.update-*`` file over ``Cargo.lock``, run it
again with ``--no-delete``, and compare (``diff -r``) ``DIR`` with the
archive's ``vendor/``: nothing may differ.
The crates' licences are in
``tools/license/components/LICENSE-librsvg-crates.txt``, which
``cargo-vendor-archive.sh licenses`` makes from the archive: regenerate it
with each new archive. The upload follows the steps below.

Updating the mirror after an SDK change
---------------------------------------

Do this when a PR that changes a package version or adds a package is merged
(or before, for a long-lived SDK PR). Space on SourceForge is limited, so the
clean-up comes before the upload, and the maintainer runs the commands that
change the mirror.

#. **Download the sources.** On Linux, with ``wget`` and ``sha256sum``
   installed, from ``tools/jenkins`` in a Natron checkout (the script sources
   ``sdk-common.sh`` from the current directory and reads ``pkg/`` next to
   itself)::

      mkdir -p /tmp/sdk-src/src
      DOWNLOAD=1 WORKSPACE=/tmp/sdk-src include/scripts/build-Linux-sdk.sh

   This downloads every source tarball of the SDK into ``/tmp/sdk-src/src``,
   builds nothing, and keeps only the files whose sha256 matches the pinned
   one. If it stops with ``unable to download``, fix the URL or the pin first;
   if the project no longer distributes that file and the mirror lacks it,
   tell the maintainer. A new archive that Natron makes (see above) is not on
   the mirror yet: make it into ``/tmp/sdk-src/src`` first.

   To cover an open SDK PR or the other maintained branch, run the same
   command from its checkout into the same directory. A
   ``*** removing ... (wrong checksum)`` line then means that two branches pin
   different files under the same name: rename the file in one of them before
   uploading anything.

#. **List the mirror**::

      echo 'ls -1 /home/frs/project/natron/Third_Party/Sources' |
          sftp -q -b - <user>@frs.sourceforge.net |
          grep -v '^sftp>' | sed 's|.*/||' | sort > /tmp/sdk-src/mirror.txt
      ls /tmp/sdk-src/src | sort | comm -23 - /tmp/sdk-src/mirror.txt > /tmp/sdk-src/missing.txt
      ls /tmp/sdk-src/src | sort | comm -12 - /tmp/sdk-src/mirror.txt > /tmp/sdk-src/present.txt

#. **Check the files already on the mirror.** A file of the right name may
   still be a different file (an older content, or another branch's file of
   the same name), and the SDK only reads it when a master site fails, so
   nobody would notice. Compare each mirror copy with the local copy, which
   already matched its pin::

      cd /tmp/sdk-src/src
      for f in $(cat /tmp/sdk-src/present.txt); do
          curl -fsSL "https://downloads.sourceforge.net/project/natron/Third_Party/Sources/$f" |
              sha256sum | sed "s|-|$f|" | sha256sum -c --quiet - || echo "BAD $f"
      done

   A ``BAD`` file must not be replaced (see "One name, one content"): give
   the file a new name in the package script and upload it under that name.

#. **Propose the clean-up.** List the files on the mirror that no maintained
   branch (RB-2.6, RB-2.7), no open SDK PR and no released tag downloads, with
   their sizes. The file names of a tag are built from variables in its
   ``pkg/*.sh``, so a ``git grep`` finds versions rather than names: the
   reliable way is a ``DOWNLOAD=1`` run of the tag's scripts with the
   download functions replaced by ones that only print their arguments. The
   git clones that a branch's ``tools/MINGW-packages/git_sources_mirror.txt``
   lists are downloaded too, though no manifest lists them: keep them. Ask
   the maintainer to approve the list; the approved files are then deleted
   with::

      { echo 'cd /home/frs/project/natron/Third_Party/Sources'
        sed 's/^/-rm /' /tmp/sdk-src/approved.txt; } | sftp -b - <user>@frs.sourceforge.net

#. **Upload the missing files**, by name, without deleting anything (sftp's
   ``put`` would replace a file of the mirror, but ``missing.txt`` lists only
   the files that the mirror doesn't have)::

      cd /tmp/sdk-src/src
      { echo 'cd /home/frs/project/natron/Third_Party/Sources'
        sed 's/^/put /' /tmp/sdk-src/missing.txt; } | sftp -b - <user>@frs.sourceforge.net

#. **Check the uploaded files** with the loop of step 3, reading
   ``missing.txt`` instead of ``present.txt``. A new file can take a few
   minutes to reach the SourceForge download mirrors, and a failed download
   also shows as ``BAD``: run the loop again a few minutes later before acting
   on a ``BAD`` file.

The corresponding source of the packages
----------------------------------------

Natron's packages bundle code under the GNU GPL and LGPL, the MPL 2.0 and the
CeCILL-C, whose licences require its source to be available to whoever gets
the binaries: Natron and the plug-ins, x264, x265, Xvid, FFmpeg, LibRaw with
its demosaic packs, Qt, PySide, Cairo, libheif, the GCC runtime on Windows,
and the other libraries of ``tools/license/components/README.md``. The
binaries are downloaded from GitHub. The source of the packages is on
GitHub too, as release assets that CI uploads with the packages, and on
SourceForge, next to the SDK's tarballs, as a second copy that the maintainer
uploads; every package has a ``SOURCES.txt`` that names both. The source of
the SDK archives and of the Windows package repository zips is on SourceForge
only, as is that of the packages published before CI uploaded their source
to GitHub.

GPL-3.0 section 6(d) allows that: the source may be on "a different server
(operated by you or a third party) that supports equivalent copying
facilities, provided you maintain clear directions next to the object code
saying where to find the Corresponding Source". GPL-2.0 section 3 and
LGPL-2.1 section 4 only count source offered "from the same place", but the
packages are conveyed under GPL-3.0 (they include OpenSSL 3, so they already
were: see ``tools/license/components/README.md``). Every GPL-2.0 component
may be conveyed under GPL-3.0: it is "version 2 or later", "version 2 or 3"
(poppler's code from Xpdf, Qt, PySide), or has another licence (Zstandard,
D-Bus). So may LGPL-2.1 code, "or later" or not (LGPL-2.1 section 3): the
option is taken by changing the notices of that copy to the GPL, which the
lines of mpg123 and Cairo, the two LGPL-2.1-only libraries (Cairo is also
under the MPL 1.1), do in ``tools/license/components/README.md``; LibRaw's
LGPL-2.1 code is GPL-3.0 in the GPL builds already. The LGPL-3.0 libraries
are conveyed under GPL-3.0 section 6 too. The rule above keeps it so.

The LGPL libraries are shipped as shared libraries, so their source is
all they need; ``tools/license/check-static-lgpl.sh`` fails a package build
that has one linked statically (the installers run it on each tree before
stripping it, while the binaries have their symbol tables).

The directions next to the binaries: the ``SOURCES.txt`` of each package
(inside it), and the notes of the releases that hold the packages. A new
pre-release of a tag gets "Source code: …" in its notes
(``attach_to_prerelease.sh``), which names the ``Natron-<commit>-*`` assets
of the release ``sources-<tag>``, the ``natron-sources-upstream-<N>``
releases and the ``Natron-<commit>/`` folder on SourceForge; the notes of
``natron_testing`` and ``natron-weekly`` point to the ``Natron-<commit>-*``
assets of ``natron-sources`` and to the ``Natron-<commit>`` folders. When
writing the notes of a stable release by hand, keep that line. The SDK archives and the
Windows package repository zips have theirs next to them on their release:
``<archive>.SOURCES.txt``, where ``<archive>`` is the asset's name without
its extension (``natron-sdk-linux-<arch>-<id>``,
``natron-sdk-macos-<arch>-<key>``, ``natron_package_repo-<version>``), and
``<archive>.sources.tar.xz``, the
output of ``collect -S`` (see below), which ``stage`` reads. They are
uploaded with the archive, and ``sdk_release.sh prune`` deletes them with it
(a ``-SOURCES.txt`` suffix would make them an archive of their own). The
archive has the same ``SOURCES.txt`` at its root (the macOS SDK as
``/opt/local/etc/natron-sdk-SOURCES.txt``). So do the SDKs that CI keeps:
the Linux SDK image ``ghcr.io/natrongithub/natron-sdk-rockylinux9`` has it
as ``/opt/Natron-sdk/SOURCES.txt``, the root of the SDK that the Linux
archive is made from, with the manifest as ``/opt/Natron-sdk.sources.tar.xz``
and the label ``org.natrongithub.sdk.sources``, which names the file and the
``Natron-<commit>/`` folder; the macOS SDK artifact of ``macos_sdk.yml``
has the two files in ``sdk-sources/``, and the zip artifact of
``build_pacman_repo.yml`` has its ``SOURCES.txt`` at its root. The
intermediate stages of a CI SDK build have none: they are parts of the SDK
of their hash or key, and they don't stay: ``linux_sdk.yml`` deletes the
``-stage<N>`` images of the Linux SDK once the final images are pushed, and
the ``sdk-state`` artifacts of the macOS SDK are kept three days. The
registry's layer cache (``:buildcache-<arch>-<stage>``) stays: every build
reads it, and from now on it holds only layers of SDK builds whose source is
on the mirror before the build (below). The Linux SDKs built before this rule
have no folder on the mirror yet: stage their source (each image's
``/opt/Natron-sdk.sources.tar.xz``, or its ``<id>.sources.tar.xz`` on the
``linux-sdk`` release, as below).

Every package workflow also uploads its packages as workflow artifacts
(kept 14 days), and only the runs that publish put them on a release, with
their source; the same holds for the SDK archives (the macOS SDK artifacts,
kept 30 days, which a pin publishes on the ``macos-sdk`` release, and the
Windows package repository zips, kept 14 days). A ``SOURCES.txt`` therefore
starts with a paragraph for
the other copies: a package or SDK archive that is not an asset of a
release of NatronGitHub/Natron (a workflow artifact of a run that published
nothing: a failed test, a dispatch on another branch, an SDK that was never
pinned) is a test build, not distributed, whose source is its commit of
NatronGitHub/Natron, with its submodules, and the other sources that its
``SOURCES-MANIFEST.txt`` lists. The SDK archive's paragraph leaves out the
Linux SDK image, which is published as soon as it is built, its source
first. The plug-in repositories' bundles don't have it: their own
workflows publish them.

Layout, under ``Third_Party/Sources``:

- ``<file>``: the upstream tarballs of the Linux SDK (see above);
- ``MacPorts/<port>/<file>``: the distfiles of the ports bundled on macOS
  (a distfile that MacPorts replaced upstream under the same name, with new
  checksums, goes to ``MacPorts/<port>/sha256-<sha256>/<file>``: the mirror
  never replaces a file);
- ``MSYS2/<file>``: the MSYS2 source packages of the packages bundled on
  Windows (the GCC runtime included);
- ``MSYS2-natron/<pkgbase>/<file>``: the upstream sources of Natron's own
  MSYS2 packages (``tools/MINGW-packages``), and the copies of makepkg's git clones
  that ``tools/MINGW-packages/git_sources_mirror.txt`` lists
  (``<name>-<commit>.git.tar.xz``), which the Windows package repository
  build takes when it can't clone a git source (the MINGW-packages
  ``README.md``, "A git source on the SDK source mirror");
- ``git/<name>-<commit>.tar.xz``: the sources that are git commits
  (osmesa-install, aom, the plug-ins);
- ``Natron-<commit>/``: one folder per Natron commit that has packages, with
  ``Natron-<commit>-src.tar.xz`` (Natron with its submodules and build
  scripts), and for each platform ``Natron-<commit>-sources-<platform>.tar.xz``
  (the packages' ``SOURCES.txt``, the manifest of every source, and on macOS
  the Portfile and ``files/`` of every bundled port, with the PortGroups they
  use and the revision of their ports tree) and
  ``SOURCES-MANIFEST-<platform>.txt``. A platform's files are those of the
  first build of the commit for that platform, and are never replaced: a
  later build of the same commit (a rolling job's weekly rebuild) has its
  upstream files on the mirror, and its own manifest only in its package's
  ``SOURCES-MANIFEST.txt``. ``<platform>`` is ``linux-<arch>``,
  ``macos-<arch>`` or ``windows-<arch>`` for the packages (with an optional
  ``-<label>`` after ``<arch>``, ``source-archive.sh collect -a
  <arch>-<label>``, for a second bundle of one commit and architecture, such
  as ``linux-x86_64-ubuntu24``), and ``<platform>-sdk-<arch>`` for an SDK;
  the qt6 SDKs of Linux and macOS are ``linux-qt6-sdk-<arch>`` and
  ``macos-qt6-sdk-<arch>``, so that the two SDKs built from one commit keep a
  manifest each (Windows has one package repository for both flavours);
- ``<repo>-<commit>/``: the same, for each commit of a plug-in repository
  (openfx-io, openfx-arena, openfx-gmic, openfx-misc) that has bundles of
  its own (see "The plug-in repositories' bundles" below).

The copy on GitHub has the same files, as release assets of
``NatronGitHub/Natron``; a plug-in repository's ``<repo>-<commit>/`` folders
are assets of that repository's own releases, under the same names, and the
upstream files that their manifests list are Natron's (see "The plug-in
repositories' bundles" below). A release asset has a flat name, under 2 GiB, and a
release holds up to 1000 assets (GitHub's
`About releases <https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases>`_),
so:

- the files of a ``Natron-<commit>/`` folder are assets of the release
  ``natron-sources`` (packages of the weekly and on-demand runs), or, for the
  packages of a release tag ``vX.Y.Z``, of the release ``sources-vX.Y.Z``,
  named ``Natron-<commit>-src.tar.xz``,
  ``Natron-<commit>-sources-<platform>.tar.xz`` and
  ``Natron-<commit>-SOURCES-MANIFEST-<platform>.txt``. The release
  ``vX.Y.Z`` itself has no source archive (it keeps the packages, their
  test results, the tutorial projects and, for a stable release, the update
  feed), so that users find there what they download to run Natron; its
  notes and each package's ``SOURCES.txt`` point to ``sources-vX.Y.Z``,
  which is never pruned. The maintainer creates ``sources-vX.Y.Z`` when
  tagging (``source-archive.sh create-sources-release vX.Y.Z``, see
  "Releases" in :doc:`github-builds`): a pre-release, so that it is never
  the latest release and the update feed stays on ``vX.Y.Z``, with its tag
  at the commit of ``vX.Y.Z`` (so its "Source code" archives are the
  release's). CI never creates it, as GitHub refuses CI's ``GITHUB_TOKEN`` a
  tag at an older commit once a workflow file has changed since; without
  it, the jobs fail before attaching anything. Its name never starts with ``v``: the
  workflows that run on ``v*`` tags (release builds, packages), the release
  feed and the scripts that read release tags would take it for a release
  of Natron (``GH_SOURCES_OF_TAG`` in ``source-archive.sh`` sets it, and
  ``source-archive_test.sh`` checks it against every workflow's tag filters);
- every other file is an asset of a release ``natron-sources-upstream-<N>``
  (1, 2, …: CI starts the next one when the newest has 900 assets), named
  after its path, with every character other than ``A-Z a-z 0-9 . _ -``
  written ``+XX``, its hexadecimal code: ``MacPorts/x264/x264-1.tar.bz2`` is
  ``MacPorts+2Fx264+2Fx264-1.tar.bz2``, ``MSYS2/mingw-w64-qt5-base-5.15.19+kde+r96-3.src.tar.zst``
  is ``MSYS2+2Fmingw-w64-qt5-base-5.15.19+2Bkde+2Br96-3.src.tar.zst``. The
  mapping is reversible: the asset names give back the paths of the mirror.
  The git archives (``git/<name>-<commit>.tar.xz``) are upstream files too:
  ``git+2F<name>-<commit>.tar.xz``. CI makes one from a clone of its
  repository, or, when the repository's server refuses the clone
  (invent.kde.org refuses GitHub's runners), copies SourceForge's archive:
  have it there before the package that needs it is built. ``stage``, run on
  the sources of the new package repository zip as below, makes it.

GitHub refuses a file of 2 GiB or more, and the scripts refuse to stage one
(the largest today, the Qt 5 source, is under 700 MB). An upload cut short
leaves an incomplete asset (its ``state`` is not ``uploaded``): the scripts
count it as missing, and ``upload`` deletes it and sends the file again
once it is 30 minutes old (until then, it may be another job's upload in
progress).

The rules of the mirror hold for both copies: an asset is never replaced
(one name, one content), and the upstream releases are pruned only from an
approved list. The two copies may differ in one case only: a distfile that
MacPorts replaced upstream under the same name goes under
``sha256-<sha256>/`` on the copy that already had the old content, so each
copy's ``SOURCES-MANIFEST-<platform>.txt`` gives the paths on that copy.

``tools/license/source-archive.sh`` does the work, in four steps:

#. **Every package build** (CI and local, weekly, release) runs ``collect``
   (from ``build-*-installer.sh``): it writes the package's ``SOURCES.txt``
   and its manifest, ``docs/sources/SOURCES-MANIFEST.txt`` (macOS:
   ``Contents/Resources/sources``). macOS and Windows list the MacPorts ports
   and MSYS2 packages that own the bundled binaries; a bundled library or
   framework binary that nothing owns (outside the prefix, or under it
   without an owner, such as a module installed with pip) is an ``unmapped``
   line, which the next step refuses. On macOS, the DMG builds also give
   ``-P``, the sources of their SDK (its extracted ``<id>.sources.tar.xz``,
   which list every port at its installed version): a port that the build's
   ports tree has at another version, or not at all, is listed with the
   Portfile, patches and distfiles of those sources, and the manifest names
   the SDK in an ``sdk`` line. Linux lists every source of the SDK,
   but doesn't check where each bundled library comes from: a library bundled
   from outside the SDK (a system package of the SDK image) is not detected.
   Today those are all under permissive licences.
#. **CI publishes the sources of the packages on GitHub**, in the job that
   publishes the packages, before them: ``publish_weekly.sh -S`` for
   ``natron_testing`` and ``natron-weekly`` (the weekly and on-demand runs of
   RB-2.6), and ``attach_to_prerelease.sh -S`` for a tag, whose sources go
   to ``sources-<tag>`` (which must exist: the job fails before creating
   the tag's release or attaching anything otherwise).
   These jobs run only on pushes, schedules, tags and ``workflow_dispatch``
   runs, never on pull requests, and upload with the workflow's
   ``GITHUB_TOKEN`` (``contents: write``, which they already had). They run
   ``source-archive.sh publish`` on the package's ``docs/sources`` (the
   Linux archives and Windows zips are extracted in the job; the macOS build
   uploads its ``Contents/Resources/sources`` as the artifact
   ``Natron-macOS-<arch>-sources``): ``stage -G`` downloads what the
   GitHub releases lack (from the upstream URLs, then SourceForge, then, for
   a distfile, ``distfiles.macports.org``), ``upload`` sends it, never
   replacing an asset, then checks the size and the sha256 digest of each
   asset it sent against the staged file, and ``check -G`` checks that every
   file of the manifests is a complete asset, with the size and the sha256
   that the manifest gives. A failure fails the job before the packages are
   uploaded: re-run the job once the cause is fixed. ``upload`` waits 8
   seconds before each file, and retries a request that GitHub refuses for
   its rate limits, or that fails on a server or network error, after 1, 5,
   15 and 60 minutes (the last wait outlasts an hourly window). GitHub
   allows 500 content-creating requests an hour, and the jobs'
   ``GITHUB_TOKEN`` 1,000 requests an hour for the whole repository
   (`Rate limits for the REST API <https://docs.github.com/en/rest/using-the-rest-api/rate-limits-for-the-rest-api>`_);
   each upload takes at least two requests (the release, then the asset).
   An incomplete asset (an upload cut short, or another job's upload in
   progress) is read again for up to 30 minutes, then deleted and sent
   again; an asset that another job completed meanwhile is left as it is.
   Each job sends only what its own packages' manifests list and GitHub
   lacks, so the first run after this copy began sends every upstream file
   of its packages, and the later runs only the new ones. That first run
   needs no preparation: the five weekly packages measured (Windows arm64
   was not; it adds a few files of its own) list about 370 upstream files,
   4.2 GB in all, and the largest job (Linux, both architectures, the SDK's
   tarballs) about 130 files and 1.7 GB, so that at 8 seconds a file no job
   spends more than about 20 minutes on its uploads, within the jobs'
   6-hour limit, and all of them fit in one upstream release. The source
   uploads of all the jobs together are about 390, or about 800 requests,
   plus the packages' own uploads: only jobs that publish in the same hour
   can reach GitHub's limits, and a throttled request waits and tries
   again, as above. The SDK archives and the Windows
   package repository zips are not on GitHub: their jobs don't run
   ``publish``, and their ``SOURCES.txt`` names SourceForge only. The
   plug-in repositories' bundles are, on their own repositories' releases
   (see "The plug-in repositories' bundles" below).
#. **The maintainer stages and uploads the sources to SourceForge** after
   each weekly or on-demand (``workflow_dispatch``) package run that
   publishes packages to ``natron_testing`` and ``natron-weekly`` (every
   Sunday for the weekly runs), and for a release before it is announced;
   after each SDK archive is published too. On the extracted packages (their
   ``docs/sources``)::

      tools/license/source-archive.sh stage -n <Natron clone> -o /tmp/src-stage \
          -u <user> <dir of each package's sources>...

   It reads the mirror's listing (read-only, with ``sftp``), downloads only
   what the mirror doesn't have, checks each sha256, makes the archives, checks
   that every file is below SourceForge's 10 GB per-file limit (larger files
   are not mirrored and can't be downloaded), and prints the two
   ``rsync --ignore-existing`` commands that upload them. Run them, then the ``check``
   command it prints. They need rsync 3: SourceForge refuses openrsync, macOS's
   ``/usr/bin/rsync`` since macOS 15 ("rsync option not allowed: --dirs"), and
   ``--mkpath``. When ``rsync`` is openrsync, ``stage`` says so and names
   MacPorts' ``/opt/local/bin/rsync`` in the commands (``port install rsync``).
   A folder that a command needs is created by rsync itself; to create one by
   hand, use ``sftp``'s ``-mkdir``. CI never uploads to SourceForge: the
   account is the maintainer's. Stage on the day: MacPorts and MSYS2 move on,
   and an MSYS2 source package that is gone from ``repo.msys2.org`` can't be
   staged any more.

   For an SDK archive or a package repository zip, download its
   ``<archive>.sources.tar.xz``, extract it into a directory, and give that
   directory to ``stage``, with the packages of the same commit (the commit in
   its ``SOURCES.txt``) or alone. For the Linux SDK, it is written once per
   image, by ``tools/docker/natron-sdk-rockylinux/build.sh``, which puts it in
   the image (``/opt/Natron-sdk.sources.tar.xz``); the ``publish`` job of
   ``linux_sdk.yml`` publishes the image's two files with the archive that it
   makes from each pinned image (and adds them to the archive of a pinned SDK
   if that one was published without them). The image, and every archive made
   from it, names the commit that built the image, which can be a commit of a
   pull request's branch (a run dispatched on that branch, whose image RB-2.6
   then reuses); the ``publish`` job tags it ``sdk/<id>``, so that it stays
   reachable once that branch is rebased or deleted (see "The SDK releases"
   in :doc:`github-builds`). The image is public as soon as a stage of it is
   pushed, so its source goes to the mirror **before** ``linux_sdk.yml`` is
   dispatched,
   at the commit to be dispatched: in a clone at that commit (``git -C
   <Natron clone> fetch origin <commit>`` and a checkout of it), list it
   for both architectures without building anything, stage it and upload
   it (``SDK_FLAVOUR=qt6`` for a qt6 image; qt5 is the default)::

      for a in x86_64 aarch64; do
          SDK_FLAVOUR=qt5 tools/license/source-archive.sh collect -S -p linux -a "$a" -n . \
              -o /tmp/sdk-sources-$a -s /tmp/sdk-sources-$a/SOURCES.txt
      done
      tools/license/source-archive.sh stage -n . -o /tmp/sdk-stage -u <user> \
          /tmp/sdk-sources-x86_64 /tmp/sdk-sources-aarch64
      # then the rsync and check commands that stage prints

   (``build.sh`` with ``PREPARE_ONLY=1`` writes the same list, as
   ``natron-sdk-sources/``, with the build context.) The ``plan`` job of
   ``linux_sdk.yml`` lists the source of its commit the same way and runs
   ``source-archive.sh staged`` on it: read-only, over HTTPS, without an
   account, it fails, and nothing is built, unless the mirror has the
   folder's ``SOURCES-MANIFEST-linux-sdk-<arch>.txt`` (qt6:
   ``SOURCES-MANIFEST-linux-qt6-sdk-<arch>.txt``) of both architectures
   and they list every source of the commit's list. A commit pushed after the
   staging needs its own folder (the upstream files are shared: only the
   folder is new). For
   an image that has no archive (one built on another branch, or one whose
   archives were pruned after 30 days), take the manifest from the image,
   without running it::

      id=$(docker create --platform linux/<amd64|arm64> <image>)
      docker cp "$id:/opt/Natron-sdk.sources.tar.xz" . && docker rm "$id"
      mkdir <dir> && tar -C <dir> -xJf Natron-sdk.sources.tar.xz

   ``macos_sdk.yml`` writes it for each
   macOS SDK, on the runner that provisioned it (``macos_sdk.sh sources``),
   which ``macos_sdk_build.yml`` publishes with it, and ``build_pacman_repo.yml``
   for each zip, which the maintainer uploads with the zip
   (``tools/MINGW-packages/README.md``). The tart SDK image keeps the
   directory in ``~admin/natron-sdk-sources`` (``tools/tart/README.md``).
   ``collect -S`` can also be run by
   hand: the Linux SDK and the Windows zip on any machine, at the commit that
   built them (``collect -S -p linux``, or ``-p windows`` with the
   ``MSYSTEM`` and ``MINGW_PACKAGE_PREFIX`` of the zip's environment, as in
   its MSYS2 shell); the macOS SDK on the machine that provisioned it
   (``collect -S -p macos``, every active port). Its ``-o`` directory, as
   ``tar -C <dir> -cJf <archive>.sources.tar.xz .``, and its ``SOURCES.txt``,
   as ``<archive>.SOURCES.txt``, are the two files of the archive.
#. **Clean-up.** On GitHub, ``publish_weekly.sh`` runs ``prune -G`` after
   each publication: it deletes the ``Natron-<commit>-*`` folders of
   ``natron-sources`` whose newest asset was uploaded more than 30 days ago
   and whose commit has no package left on ``natron-weekly`` or
   ``natron_testing`` and isn't the run's own, so that a folder follows the
   retention of the packages of its commit. When those lists can't be read,
   or are empty, the job fails and nothing is pruned; a failed ``prune``
   fails it too. It never deletes a ``sources-vX.Y.Z`` release's assets or
   an upstream file. ``upload`` refuses to take ``natron-sources`` past 900
   assets (GitHub's limit is 1000), and warns from 800. Two jobs that prune
   at once are fine: an asset that the other deleted is skipped. Every
   repository, the plug-in repositories included, follows the same rule on
   its own releases (see "The plug-in repositories' bundles" below). On
   SourceForge, a
   ``Natron-<commit>`` folder stays as long as any package
   or SDK of that commit is published, on GitHub or on SourceForge: ``prune``
   takes the published commits and prints the ``sftp`` commands that delete
   the other folders. It never prints an upstream file: those are deleted
   only from an approved list (see "Rules"), which keeps every file that a
   kept manifest lists. These read-only commands list the published commits
   (a 7-character prefix keeps every folder that it starts). They stop at the
   first error (an expired ``gh`` token, a network failure) and at a source
   that gives no commit, rather than give a short list to ``prune``::

      rm -f /tmp/published.txt
      (
          set -euo pipefail
          d=$(mktemp -d)
          trap 'rm -rf "$d"' EXIT
          # count FILE SOURCE: FILE has the commits of SOURCE; none is an error
          count() { n=$(wc -l < "$1" | tr -d ' '); echo "$2: $n lines" >&2; [ "$n" -gt 0 ] || { echo "Error: no commit from $2" >&2; exit 1; }; }
          # natron-weekly: the commit in the name of each dated package
          gh release view natron-weekly -R NatronGitHub/Natron --json assets --jq '.assets[].name' > "$d/assets"
          sed -E -n 's/.*-[0-9]{8}-([0-9a-f]{7})([.-].*)?$/\1/p' "$d/assets" > "$d/weekly"
          count "$d/weekly" natron-weekly
          # natron_testing: the first line of each -commit.txt and -commits.txt
          gh release download natron_testing -R NatronGitHub/Natron -p '*-commit.txt' -p '*-commits.txt' -D "$d/testing"
          awk 'FNR == 1 { print $NF }' "$d"/testing/* > "$d/testing.txt"
          count "$d/testing.txt" natron_testing
          # every tag: the releases, on GitHub and on SourceForge, are kept
          git -C <Natron clone> tag -l 'v*' > "$d/tag-names"
          while read -r t; do git -C <Natron clone> rev-parse "$t^{commit}"; done < "$d/tag-names" > "$d/tags"
          count "$d/tags" "the tags"
          # the SDK archives and package repository zips: the commit in each <archive>.SOURCES.txt;
          # an archive without one is an error (its commit would be missing)
          for r in linux-sdk macos-sdk windows-mingw-package-repo; do
              gh release view "$r" -R NatronGitHub/Natron --json assets --jq '.assets[].name' > "$d/$r.assets"
              # (an archive above 2 GiB is in parts: .tar.zst.partaa, ...)
              sed -n -E 's/\.(tar\.zst|zip)(\.partaa)?$//p' "$d/$r.assets" | while read -r a; do
                  grep -qxF "$a.SOURCES.txt" "$d/$r.assets" || { echo "Error: $r: $a has no $a.SOURCES.txt" >&2; exit 1; }
              done
              gh release download "$r" -R NatronGitHub/Natron -p '*.SOURCES.txt' -D "$d/sdk-$r"
          done
          sed -n -E 's/.* commit ([0-9a-f]{40}):$/\1/p' "$d"/sdk-*/*.SOURCES.txt > "$d/sdk"
          count "$d/sdk" "the SDK archives"
          # the Linux SDK images: the commit in the label of each <hash>-<arch> image and of
          # each pinned <key>-<YYYYMMDD>-<run>-<arch> one (never moved: an older pinned image
          # stays when a rebuild moves <key>-<arch>); an image without the label is an error
          img=ghcr.io/natrongithub/natron-sdk-rockylinux9
          gh api --paginate /orgs/NatronGitHub/packages/container/natron-sdk-rockylinux9/versions \
              --jq '.[].metadata.container.tags[]' | grep -E '^[0-9a-f]{16}-([0-9]{8}-[0-9]+-)?(amd64|arm64)$' > "$d/image-tags"
          while read -r t; do
              l=$(docker buildx imagetools inspect "$img:$t" --format '{{ index .Image.Config.Labels "org.natrongithub.sdk.sources" }}')
              c=$(sed -n -E 's|.*/Natron-([0-9a-f]{40})/$|\1|p' <<< "$l")
              [ -n "$c" ] || { echo "Error: $img:$t has no org.natrongithub.sdk.sources label" >&2; exit 1; }
              echo "$c"
          done < "$d/image-tags" > "$d/images"
          count "$d/images" "the SDK images"
          # the plug-in repositories' bundles: the commit in each <build>.SOURCES.txt of their
          # releases, the commit in the name of each dated asset (<YYYYMMDD>-<sha>), and the
          # commit of each published release's tag (source-archive.sh published, which warns
          # about an archive that no <build>.SOURCES.txt covers: every published bundle needs
          # one, or is deleted from its release)
          for r in openfx-io openfx-arena openfx-gmic openfx-misc; do
              tools/license/source-archive.sh published -R "NatronGitHub/$r"
          done > "$d/plugins"
          count "$d/plugins" "the plug-in releases"
          sort -u "$d/weekly" "$d/testing.txt" "$d/tags" "$d/sdk" "$d/images" "$d/plugins" > "$d/published.txt"
          mv "$d/published.txt" /tmp/published.txt
      )
      tools/license/source-archive.sh prune -u <user> $(cat /tmp/published.txt)

   Listing the images needs ``gh`` with the ``read:packages`` scope
   (``gh auth refresh -s read:packages``), although the images are public;
   reading their labels needs no ``docker login``. On an
   error, ``/tmp/published.txt`` is not written, and ``prune`` without
   a commit refuses to run. The block also stops on a published archive that
   has no ``.SOURCES.txt``, and on an SDK image without the label (one
   built before the label): it has no directions to its source, so delete
   it once nothing pins it. Two commands list them, as dry runs, and delete
   them with ``-x``, which they refuse without ``-k``: on a release,
   ``.github/workflows/sdk_release.sh prune -S -u ERE -k ID... TAG
   PREFIX...`` (the ERE and PREFIXes of that release's retention step), and
   in the registry, ``.github/workflows/linux_sdk.sh delete-unsourced -k
   sha256:DIGEST...`` (``-x`` needs a token with ``delete:packages``). Their
   ``-k`` are everything pinned: the SDKs and image digests of
   ``tools/sdk-pins.txt`` and the Windows zips of
   ``tools/MINGW-packages/windows_pacman_repo_version.txt``, at RB-2.6,
   RB-2.7, the merge queue's branches, the heads of the open pull requests,
   the release tags, and the Natron commits that the plug-in repositories'
   workflows pin. These read-only commands list them, as ``$keep_ids`` (for
   ``prune -S``) and ``$keep_digests`` (for ``delete-unsourced``). Run them
   as a bash script, which stops at the first listing or read that fails,
   just before the deletion, and the two dry runs again with them::

      set -euo pipefail
      R=NatronGitHub/Natron
      t=$(mktemp -d)
      trap 'rm -r "$t"' EXIT
      # the refs whose pins are kept, one listing per file (a failed listing stops): the maintained
      # branches, the merge queue's branches, the heads of the open pull requests, the release tags,
      # and the Natron commits that the plug-in repositories pin
      printf '%s\n' RB-2.6 RB-2.7 > "$t/branches"
      gh api "repos/$R/git/matching-refs/heads/gh-readonly-queue/" --jq '.[].object.sha' > "$t/queue"
      gh pr list -R "$R" --state open --limit 1000 --json headRefOid --jq '.[].headRefOid' > "$t/prs"
      gh api "repos/$R/git/matching-refs/tags/v" --jq '.[].ref | ltrimstr("refs/tags/")' > "$t/tags"
      : > "$t/plugins"
      for p in openfx-io openfx-misc openfx-arena openfx-gmic; do
        ws=$(gh api "repos/NatronGitHub/$p/contents/.github/workflows" --jq '.[] | select(.name | test("[.]ya?ml$")) | .path')
        for w in $ws; do
          y=$(gh api -H 'Accept: application/vnd.github.raw' "repos/NatronGitHub/$p/contents/$w")
          { grep -oE '(NatronGitHub/Natron[^ ]*@|NATRON_CI[A-Z_]*:? *)[0-9a-f]{40}' <<< "$y" || true; } |
            grep -oE '[0-9a-f]{40}$' >> "$t/plugins" || true
        done
      done
      refs=$(sort -u "$t"/branches "$t"/queue "$t"/prs "$t"/tags "$t"/plugins)
      # their pins (a ref without the file: HTTP 404, skipped; any other error stops)
      : > "$t/pins.txt"
      for ref in $refs; do
        for f in tools/sdk-pins.txt tools/MINGW-packages/windows_pacman_repo_version.txt; do
          if out=$(gh api -H 'Accept: application/vnd.github.raw' "repos/$R/contents/$f?ref=$ref" 2> "$t/err"); then
            { grep -v '^#' <<< "$out" || true; } >> "$t/pins.txt"
          elif ! grep -q 'HTTP 404' "$t/err"; then cat "$t/err" >&2; echo "cannot read $f at $ref: stop" >&2; exit 1; fi
        done
      done
      # -k for prune -S (archive ids and zip versions) and for delete-unsourced (image digests)
      keep_ids=$( { awk 'NF == 4 { print $3 }' "$t/pins.txt"
        { grep -oE '^[0-9]{8}-[0-9]+$' "$t/pins.txt" || true; } | sed 's/^/natron_package_repo-/; p; s/-/-clangarm64-/'; } | sort -u | sed 's/^/-k /')
      keep_digests=$(awk 'NF == 4 && $2 ~ /^linux-/ { print "-k sha256:" $4 }' "$t/pins.txt" | sort -u)

   A macOS SDK archive published without them can only be deleted (its
   sources can be listed only where it was provisioned). For a Linux SDK
   archive or a zip published without them, either delete it, or run ``collect -S`` at the commit that
   built it (step 2: the ``commit`` line of the Linux archive's
   ``natron-sdk.txt``, the run of ``build_pacman_repo.yml`` for a zip) and
   upload its two files with ``sdk_release.sh upload``. Adding them moves the
   archive's date, which is the newest of its assets' upload dates: the
   retention rule then counts it as a new archive.

**A file that can't be downloaded.** ``stage -G`` takes each file from its
upstream URLs, then SourceForge, then, for a distfile,
``distfiles.macports.org``. A file that none of them serves any more
(SourceForge down, a distfile removed upstream) stops the job's ``publish``
with ``cannot download <path>``, and the packages that list it are not
published until it is fixed. Find a copy with the sha256 that the manifest
gives (MacPorts keeps its distfiles in
``/opt/local/var/macports/distfiles/<port>/``; an older stage or a
SourceForge download also does), put it at its path in a tree
(``<dir>/Third_Party/Sources/<path>``), send it with ``upload`` as below, and
run the job again.

**A tree staged by hand** (``stage -o <dir>``, for instance while
SourceForge refuses uploads) goes to GitHub with ``upload``, which sends
every file that the GitHub releases lack, as ``publish`` does, and nothing
else. Run it with ``gh`` logged in as a maintainer, then ``check -G`` on the
same packages' sources::

   export GH_REPO=NatronGitHub/Natron
   tools/license/source-archive.sh upload <dir>/Third_Party/Sources
   tools/license/source-archive.sh check -G <dir of each package's sources>...

For a tree of a release's packages, give ``-t vX.Y.Z`` to both commands:
the folder goes to ``sources-vX.Y.Z``.

The plug-in repositories' bundles
---------------------------------

openfx-io, openfx-arena, openfx-gmic and openfx-misc also publish bundles of
their own: weekly zips on their ``natron_testing`` release, and openfx-misc
its releases. They are GPL-2.0-or-later (openfx-gmic is CeCILL-C or CeCILL
2.0 (dual), conveyed under GPL-3.0 because it includes G'MIC filters under
GPL-3.0; its GPL build leaves out the filters whose licences add further
restrictions to GPL-3.0, under CC BY-NC-SA and CC BY-SA 3.0, and keeps seven
CeCILL-B community files, whose credit requirement it takes as
author-attribution terms that GPL-3.0 section 7(b) allows; CeCILL-C in its
COMMERCIAL builds) and bundle, or compile in, code
whose licence requires its source: FFmpeg, LibRaw with its GPL demosaic
packs and libheif (openfx-io); poppler, SoX, librsvg, Cairo, Pango and GLib
(openfx-arena); G'MIC and CImg (openfx-gmic, openfx-misc). Their source
follows the rules of Natron's packages, in a ``<repo>-<commit>/`` folder of
the same mirror, under GPL-3.0 section 6(d) as well. A repository's bundles
have their source on the mirror once its bundle jobs do what this section
describes; until then, they have none.

To give a bundle its source, the job that makes it calls Natron's
``source-archive.sh`` (never a copy), from the Natron checkout that it
already has, before it strips and zips the bundle:

- ``collect -i <repo>-<commit> -n <Natron checkout>`` writes the bundle's
  ``SOURCES.txt`` and its manifest. The manifest lists Natron's tree at that
  checkout's commit as a git source (its build and licence scripts).
- A Linux bundle built with the Linux SDK archive gives ``-K <dir>``, the
  extracted ``<archive>.sources.tar.xz`` of that archive (``collect`` refuses
  one of another architecture): its list is the SDK's own, and Natron's tree
  is also listed at the SDK's commit.
- A macOS bundle built with the macOS SDK, and a Windows bundle built in
  MSYS2 with Natron's package repository, list the ports and packages that
  own their libraries, as Natron's packages do. That list is right only if
  the job collects on the ports of the restored SDK, without syncing or
  updating them first (or, on macOS, gives ``-P`` with the extracted
  ``<id>.sources.tar.xz`` of that SDK, for the ports that the ports tree has
  at another version), and installs the package repository from the same
  Natron checkout as ``-n``: ``collect`` finds the sources of Natron's own
  MSYS2 packages through that checkout's ``tools/MINGW-packages``. A package
  of one of their pkgbases that MSYS2's CI built (its packager in pacman's
  database) gets MSYS2's source package, at any version; any other one is a
  Natron build, which gets the checkout's sources at the checkout's version,
  and makes ``collect`` fail at another.
- A port or package that the bundle links statically owns no bundled file,
  so ``collect`` can't find it: the job names it with ``-l`` (macOS: the
  port, such as ``ImageMagick7``, the ``+natron`` variant that openfx-arena
  links; Windows: the package, with or without its ``MINGW_PACKAGE_PREFIX``,
  such as ``natron_imagemagick``), and ``collect`` lists it with its
  sources, as for a port or package that owns a bundled file, or fails if
  it isn't installed. This replaces mapping a copy of one of the
  port's or package's own files into the bundle to get it listed. Natron's
  own packages do the same for openfx-arena's ImageMagick and, on Windows,
  for Shadertoy's OSMesa package.
- OSMesa and its LLVM, which Shadertoy links statically, are not MacPorts
  ports on macOS (osmesa-install builds them in ``/opt/osmesa`` and
  ``/opt/llvm``), and Natron's Windows ``osmesa`` package is osmesa-install's
  prebuilt archive. ``-M <osmesa dir>[:<llvm dir>]`` lists their sources as the
  Linux SDK does: the Mesa, GLU and LLVM tarballs that
  ``tools/jenkins/include/scripts/pkg/osmesa.sh`` pins, and osmesa-install
  at the commit that built them (the ``osmesa-install-commit`` stamp of the
  macOS install, the ``_commit`` of the Windows package's ``PKGBUILD``).
  ``collect`` fails if the installed Mesa or
  LLVM is another version. Shadertoy is GPL, so their source is part of
  its corresponding source, although their own licences (MIT, Apache 2.0)
  don't require it. Natron's macOS and Windows packages and the macOS SDK
  archive pass it. The Windows package repository zip (``collect -S -p
  windows``) lists the same sources for its ``osmesa`` package without
  ``-M``, at the ``PKGBUILD``'s ``_commit``, checked against the versions in
  that ``PKGBUILD``.
- A bundle built without Natron's SDK (MSVC, a distribution's packages)
  gives ``-N``: no package is listed, and every bundled library is
  ``unmapped`` unless an ``-x`` expression matches it (a library whose
  licence needs no source, such as Microsoft's ``vcomp140.dll``). On Linux,
  a plug-in bundle needs ``-K`` or ``-N``.
- A source that the build downloads itself, outside the SDK's ports and
  packages (G'MIC's tarball, CImg's ``CImg.h``), is given with ``-f``, a
  file of ``<name><TAB><sha256><TAB><urls>[<TAB><size>]`` lines; a git tree
  that it builds from (the vcpkg checkout that builds the zlib and libpng
  that openfx-gmic's MSVC bundle links statically) with ``-g``. The sha256
  is that of the file that the build used. The name is its path on the
  mirror, whose files never change content, so it carries the version
  (``gmic_<version>.tar.gz``, or a folder ``<name>/<commit>/``, as
  ``CImg/<commit>/CImg.h``), and ``collect`` refuses the folders of the
  other sources (``git/``, ``MacPorts/``, ``MSYS2*``, ``sha256-*``, the
  packages' folders). A library linked statically from a port or package of
  the SDK is named with ``-l``, and OSMesa with ``-M`` (above), not with
  ``-f``: ``collect`` then lists the sources of the port or package that was
  installed, and checks that it is.
- ``check-static-lgpl.sh`` runs on the bundle before it is stripped.
- The bundle's licence notices give the GPL-3.0 text and, for each
  LGPL-2.1-only library (Cairo, mpg123), the line of
  ``tools/license/components/README.md`` that conveys it under GPL-3.0, as
  Natron's packages do (``collect_bundled_licenses.sh`` copies them into
  the folder of each library of Natron's Linux SDK, MSYS2 package or
  MacPorts port, also when the package or port ships licence files of its
  own): the rules above, which allow the source on SourceForge, hold for the
  bundles only then.

A plug-in repository's bundles copy no upstream file. Their ``SOURCES.txt``
says that a source package of a Linux distribution, and an archive of zlib
or libpng, are at the URLs that the manifest gives, that a git source is in
its repository at its commit, and that every other upstream archive of the
manifest is on Natron's mirrors (SourceForge and the
``natron-sources-upstream-<N>`` releases of NatronGitHub/Natron) under the
path that the manifest gives. Their manifests come from these sources:

- the files of Natron's SDK: those of the ``-K`` SDK, the MacPorts ports and
  MSYS2 packages that own the bundled libraries, and the OSMesa tarballs of
  ``-M``.
  Natron's mirrors have a MacPorts or MSYS2 file only if a Natron package
  of the same version listed it: true when the plug-in builds with the SDK
  of its Natron pin and Natron has published a package with it, but not
  always for a bundle built on a rolling MSYS2 (openfx-io's and
  openfx-arena's Windows builds install MSYS2's packages of the week), whose
  package may be newer than Natron's last one;
- the ``-f`` files that the plug-in's build downloads. ``collect -i`` fails
  unless each one is, by its path and sha256, in one of three lists:
  ``plugin_upstream``, a list in ``source-archive.sh`` of the upstream files
  that the plug-ins build from and that Natron's SDK doesn't have (G'MIC's
  tarball, CImg's headers and pocketfft's header); the OSMesa pins of the
  Natron tree; or the Linux SDK's list of sources at the Natron tree's
  commit. That last list is the one of the Linux SDK that
  ``tools/sdk-pins.txt`` pins there for the ``SDK_FLAVOUR`` flavour (by
  default qt5), because the SDK's key hashes the scripts that write it, and
  every Natron Linux package lists it. openfx-io's FFmpeg, OpenColorIO,
  OpenImageIO, libjxl and SeExpr tarballs, which its Ubuntu bundle builds
  from, are in it. A listed path with another sha256 is reported with both
  checksums. A file also passes when every one of
  its URLs is in ``plugin_urls``, the upstream servers that keep their
  releases: Ubuntu's, Debian's and Launchpad's for a distribution's source
  packages, and zlib's and libpng's (``github.com/madler/zlib``,
  ``github.com/pnggroup/libpng``, ``download.sourceforge.net/libpng``) for
  openfx-gmic's static zlib and libpng, those of its Linux build and its
  vcpkg archives; a URL with a ``.`` or ``..`` path segment is refused.
  Those are
  referenced by their upstream URLs, not mirrored, as is the vcpkg tree
  that openfx-gmic gives with ``-g`` (``github.com/microsoft/vcpkg``, at
  its baseline commit). The check is local, with no network, and needs nothing
  of the Natron checkout but ``tools/license/source-archive.sh``,
  ``tools/jenkins/include/scripts/pkg/osmesa.sh`` for the OSMesa tarballs,
  and ``tools/jenkins/sdk-common.sh`` and ``tools/jenkins/include/scripts/``
  for the Linux SDK's files. It reads that list with
  ``build-Linux-sdk.sh``'s ``SOURCES_LIST`` mode, for both architectures,
  and only when a file is in none of the other lists; when it can't read
  the list, it reports the files and says why.

Every Natron package lists ``plugin_upstream``'s files in its manifest, so
that the ``publish`` and ``stage`` that copy Natron's own upstream files
copy them to both of Natron's mirrors; Natron's packages bundle the
plug-ins built from G'MIC, CImg and pocketfft (openfx-gmic, openfx-misc and
openfx-io), so these files are part of their source too (Natron builds
openfx-gmic against its SDK's zlib and libpng, which are not on this list).
When a plug-in repository changes one of these pins, its maintainer adds
the new file to ``plugin_upstream`` first, the old line staying while a
published bundle points to it.

The order matters, as the source must be available when the bundle is.
After a change to ``plugin_upstream`` (or the first time), the plug-in
repository bumps its Natron pin only once Natron's next weekly packages
have published, which copies the files to GitHub, and the maintainer has
staged those packages on SourceForge. Until then, openfx-misc keeps its
``natron-sources-upstream-1``. ``publish`` checks that the source is
there: its ``check -G`` fails when an upstream file of the bundles is on
neither of Natron's mirrors, and the job's bundles are then not published
(their folder is already uploaded). A file that only SourceForge has, not
yet Natron's ``natron-sources-upstream-<N>`` releases, gives a warning
that counts and names those files, and the bundles are published: one
mirror is enough for GPL-3.0 section 6(d). Natron's releases get the file
only when the maintainer uploads it by hand (below), or when Natron's own
packages bring the same file. A file that SourceForge refuses to answer
for, while it is busy, counts as missing. A
plug-in repository whose Windows bundles are built on a rolling MSYS2 meets
this whenever MSYS2 has moved since Natron's last Windows package: the
maintainer then copies the missing files by hand (below).

This is enough for GPL-3.0 section 6(d), which allows the corresponding
source on "a different server (operated by you or a third party)", provided
there are clear directions next to the object code and that "you remain
obligated to ensure that it is available for as long as needed". Natron's
mirrors keep the upstream files for as long as a package or bundle lists
them, so the plug-in repositories need no copy of their own. The sources
that ``plugin_urls`` accepts, and the git sources, are referenced at their
upstream servers and repositories, which the maintainer chose to rely on
instead of a copy; the check accepts them by their URL only, and does not
check that a URL lasts.

The job that publishes the bundles of a commit (on ``natron_testing``, or on
a release) first publishes their source on its own repository's releases, as
Natron's package jobs do, with that repository's ``GITHUB_TOKEN``
(``contents: write``)::

   tools/license/source-archive.sh publish -R NatronGitHub/<repo> \
       -n https://github.com/NatronGitHub/<repo> <the sources/ of each bundle>...

``-R`` defaults to ``GH_REPO``, then ``GITHUB_REPOSITORY``; without any of
them, ``publish`` takes only Natron's folders. The ``<repo>-<commit>`` folder
goes to the repository's ``natron-sources`` release, which ``publish``
creates on the first run, and nothing else: no upstream file. ``upload``
refuses an upstream file on a plug-in repository's releases. The
``natron-sources-upstream-<N>`` releases that a plug-in repository has from
before (openfx-misc's ``natron-sources-upstream-1``) are never touched by
``publish``, ``prune -G`` or ``published``: they are deleted by hand, on the
maintainer's approval, once no published bundle points to them.
``publish`` refuses a folder whose
``<repo>`` is not the repository's name, so that a bundle's source never
lands on another repository's releases. A failure fails the job before the
bundles are uploaded. ``prune -G`` only ever deletes the repository's own
folders. The bundle's ``SOURCES.txt`` names this
release first and SourceForge second.

Every repository, Natron included, prunes its ``natron-sources`` release by
the same rule. A folder on ``natron-sources`` stays while its bundle is
published. Weekly and release folders also stay for 30 days after their
newest upload. Per-push-only folders, where a repository has them (only
openfx-misc), stay for 2 days after their newest upload. The jobs apply it
this way:

- Pruning runs after a successful publication only: as the last step after
  the upload, in a script that runs under ``set -e``, or as a job of its own
  that needs the publishing job and runs only when it succeeded
  (``if: ${{ !cancelled() && needs.<publish>.result == 'success' }}``).
- The list of the published commits is read in its own command
  (``source-archive.sh published -R NatronGitHub/<repo>`` in the plug-in
  repositories; in Natron, ``publish_weekly.sh`` reads the commits of the
  packages on ``natron-weekly`` and ``natron_testing``), never in a process
  substitution, whose exit status is lost. If it fails or gives an empty
  list, the job fails with an ``::error::`` annotation and nothing is
  pruned. If ``prune`` itself fails, the job fails too.
- The commits kept are those of that list plus the run's own commit, with
  ``prune -G -d 30``. openfx-misc, whose per-push folders need the shorter
  delay, runs ``prune -G -d 0`` instead, with explicit keep lists: the
  commits that ``published`` lists, the folders uploaded in the last 2 days,
  and the weekly and release folders uploaded in the last 30 days. Together
  they give the 2-day rule for its per-push folders and the 30-day rule for
  the others.

The bundle's archive, ``<build>.zip``, ``<build>.tar.gz`` or
``<build>.tar.xz``, has ``SOURCES.txt`` at its root and the ``collect -o``
directory as ``sources/``. Its release has the same ``SOURCES.txt`` next to
it, as ``<build>.SOURCES.txt``, where ``<build>`` is the archive's name
without its extension; the other archives of the same build (a debug
symbols archive, a plug-in packaged alone), named ``<build>-<part>`` where
``<part>`` doesn't start with a date, share it. The clean-up above reads
these files. An archive that none covers (a bundle built before its
repository collected its source, or a test bundle of a job that doesn't)
is not an error, and no code deletes it: ``published`` still keeps its commit
when the commit is in its name (a dated build) or is that of its release's
tag (a release that is not a draft), and the bundle stays on its release
until its retention, if it has one, deletes it. A test bundle of a job
that doesn't collect its source must not stay published without it:
whoever published it deletes it from its release by hand as soon as it is
published, and the maintainer deletes any that is left.
``published`` warns about release assets that have no SOURCES.txt
(bundles made before their source was collected); those warnings are
expected.

**On natron_testing**, the weekly bundles are published by Natron's reusable
workflow ``weekly_release.yml`` (see :doc:`github-builds`), which does all of
the above when its caller sets ``sources: true``. Its ``publish`` job then
starts with a step that takes, among the files that the job will upload
(its ``files`` globs, ``*`` by default), each ``<build>.SOURCES.txt`` and
the ``sources/`` of its archive; it fails if an archive has no
``SOURCES.txt`` of its build, and runs ``publish -R`` once per commit of the
manifests, on the caller's repository. The job then uploads the bundles
and, last, runs the clean-up above. The job runs one at a time per
repository, whatever its tag (its concurrency group is
``weekly-release-<owner>/<repo>``), so that another run's clean-up can't
delete the folder of a commit between its ``publish -R`` and the upload of
its bundles. Its ``source-archive.sh`` is the one at the caller's
``script_ref``, the commit that the caller pins the workflow to. No other change is needed
in the caller, whose ``publish`` job already grants ``contents: write``::

   publish:
     needs: [key, build, test]
     uses: NatronGitHub/Natron/.github/workflows/weekly_release.yml@<sha>
     permissions:
       contents: write
     with:
       script_ref: <sha>
       ...
       artifacts: pkg-*
       sources: true

Before it sets ``sources: true``, a repository makes every bundle of those
artifacts with its source (``collect -i``, the list above) and pins a Natron
commit whose ``weekly_release.yml`` has the input. Two bundles of one
commit and one platform (such as two Linux x86_64 bundles built on two
distributions) need their own platform name (``collect -a ARCH-LABEL``):
``stage`` takes one directory per platform. The name of the
``SOURCES.txt``, ``<prefix><date>-<sha>.SOURCES.txt``, makes it part of the
zip's build for the 30-day retention (``sdk_release.sh prune``), so that the
two are deleted together. A job that publishes bundles elsewhere
(openfx-misc's releases, a bundle uploaded under a stable name only) runs
the same steps itself: ``publish`` before it uploads them, then the
clean-up, under the same concurrency group, with ``cancel-in-progress:
false``, since GitHub applies a group across all the workflows of a
repository.

The maintainer stages each repository's bundles with Natron's, on the same
days: download the archives of a commit, extract their ``sources/``
directories, and give them to ``stage``, with ``-n`` a clone of that
plug-in repository that has the commit (one ``stage`` per repository and
commit; for a run on a branch, ``git -C <clone> fetch origin <commit>``
first)::

   tools/license/source-archive.sh stage -n <openfx-io clone> -o /tmp/src-stage-io \
       -u <user> <the sources/ of each openfx-io bundle>...

It stages the ``<repo>-<commit>/`` folder alone, with
``<repo>-<commit>-src.tar.xz`` (the plug-in repository with its
submodules): as on GitHub, it copies no upstream file and no git archive of
the bundles, whose ``SOURCES.txt`` points to Natron's mirrors, to their
distribution or to their repository. ``check`` (``check -G`` in
``publish`` too) checks the folder, and that Natron's mirrors have each
upstream file of the bundles' manifests: SourceForge, the same tree, or,
with ``-G``, the ``natron-sources-upstream-<N>`` releases of
NatronGitHub/Natron, read only, or else SourceForge, with a warning. It
doesn't check the git sources and the files whose URLs are all in
``plugin_urls``, which are at their URLs, and says so. A
``<repo>-<commit>/`` folder stays as long as a bundle of that commit is
published: ``prune`` deletes it otherwise, and never touches a folder
without a manifest.

A bundle's sources job can check its upstream files right after
``collect``, before anything is published::

   tools/license/source-archive.sh staged <the collect -o directory>...

For a plug-in bundle, ``staged`` asks SourceForge over HTTPS, without an
account, for each upstream file of the manifest that Natron's mirrors keep
(the same files as ``check``), and fails if one is missing, naming it, or if
SourceForge can't be read. It also says whether the bundle's
``<repo>-<commit>/`` folder is on SourceForge yet; a folder that isn't
there doesn't fail, since the plug-in repository's ``publish`` and the
maintainer's ``stage`` upload it later. A file that Natron's mirrors lack
is usually an MSYS2 source package of a Windows bundle built on a rolling
MSYS2, newer than Natron's last Windows package. The maintainer copies such files to
both mirrors by hand: ``stage`` doesn't, since a plug-in bundle's ``stage``
stages its folder only. Each one is downloaded from the URL that the manifest
gives, under its path in the manifest, into a tree of its own, which then
goes to SourceForge and to Natron's releases (``upload`` puts each file on
the newest ``natron-sources-upstream-<N>``, which it creates the first
time, never replaces an asset, and checks what it sent; it needs ``gh``
logged in as a maintainer)::

   mkdir -p /tmp/src-up/Third_Party/Sources/MSYS2
   cd /tmp/src-up/Third_Party/Sources
   curl -fL -o MSYS2/<file> https://repo.msys2.org/mingw/sources/<file>  # each missing file
   find . -type f | sed 's|^\./||' > ../../upload-upstream.txt
   rsync -av --ignore-existing --files-from=../../upload-upstream.txt ./ \
       <user>@frs.sourceforge.net:/home/frs/project/natron/Third_Party/Sources/
   <Natron clone>/tools/license/source-archive.sh upload -R NatronGitHub/Natron \
       /tmp/src-up/Third_Party/Sources
   <Natron clone>/tools/license/source-archive.sh staged <the sources/ of each bundle>...

On macOS, ``rsync`` is MacPorts' ``/opt/local/bin/rsync``: SourceForge
refuses macOS's openrsync. Before the upload, check each file that the
manifest pins (its ``file`` line has a sha256, not ``-``, in the third
column): ``shasum -a 256 <path>`` must print that sha256. MSYS2's source
packages are not pinned. ``staged`` checks the SourceForge copy only; when
the bundle is published, the ``check -G`` of ``publish`` checks the GitHub
copy, and warns about each file that only SourceForge has.
