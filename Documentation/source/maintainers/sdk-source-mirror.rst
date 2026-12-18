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

.. contents::
   :local:
   :depth: 2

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
  against the value pinned in the package script. Never upload a file whose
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
  list (the ``git/Natron-<commit>.tar.xz`` of the plug-in bundles included) (see "The
  corresponding source of the packages" below).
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
   tell the maintainer.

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
   download functions replaced by ones that only print their arguments. Ask
   the maintainer to approve the list; the approved files are then deleted
   with::

      { echo 'cd /home/frs/project/natron/Third_Party/Sources'
        sed 's/^/-rm /' /tmp/sdk-src/approved.txt; } | sftp -b - <user>@frs.sourceforge.net

#. **Upload the missing files**, by name, without deleting anything::

      cd /tmp/sdk-src/src
      rsync -av --ignore-existing $(cat /tmp/sdk-src/missing.txt) \
          <user>@frs.sourceforge.net:/home/frs/project/natron/Third_Party/Sources/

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
binaries are downloaded from GitHub; their source is on SourceForge, next to
the SDK's tarballs, and every package has a ``SOURCES.txt`` that says where.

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
pre-release of a tag gets "Source code: … ``Natron-<commit>/``" in its notes
(``attach_to_prerelease.sh``); the notes of ``natron_testing`` and
``natron-weekly`` point to the ``Natron-<commit>`` folders. When writing the
notes of a stable release by hand, keep that line. The SDK archives and the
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
intermediate stages of a CI SDK build (the ``-stage<N>`` images of the
Linux SDK, the ``sdk-state`` artifacts of the macOS SDK, kept three days)
have none: they are parts of the SDK of their hash or key.

Layout, under ``Third_Party/Sources``:

- ``<file>``: the upstream tarballs of the Linux SDK (see above);
- ``MacPorts/<port>/<file>``: the distfiles of the ports bundled on macOS
  (a distfile that MacPorts replaced upstream under the same name, with new
  checksums, goes to ``MacPorts/<port>/sha256-<sha256>/<file>``: the mirror
  never replaces a file);
- ``MSYS2/<file>``: the MSYS2 source packages of the packages bundled on
  Windows (the GCC runtime included);
- ``MSYS2-natron/<pkgbase>/<file>``: the upstream sources of Natron's own
  MSYS2 packages (``tools/MINGW-packages``);
- ``git/<name>-<commit>.tar.xz``: the sources that are git commits
  (osmesa-install, aom, the plug-ins);
- ``Natron-<commit>/``: one folder per Natron commit that has packages, with
  ``Natron-<commit>-src.tar.xz`` (Natron with its submodules and build
  scripts), and for each platform ``Natron-<commit>-sources-<platform>.tar.xz``
  (the packages' ``SOURCES.txt``, the manifest of every source, and on macOS
  the Portfile and ``files/`` of every bundled port, with the PortGroups they
  use and the revision of their ports tree) and
  ``SOURCES-MANIFEST-<platform>.txt``. ``<platform>`` is ``linux-<arch>``,
  ``macos-<arch>`` or ``windows-<arch>`` for the packages, and
  ``<platform>-sdk-<arch>`` for an SDK; the qt6 SDKs of Linux and macOS are
  ``linux-qt6-sdk-<arch>`` and ``macos-qt6-sdk-<arch>``, so that the two
  SDKs built from one commit keep a manifest each (Windows has one package
  repository for both flavours);
- ``<repo>-<commit>/``: the same, for each commit of a plug-in repository
  (openfx-io, openfx-arena, openfx-gmic, openfx-misc) that has bundles of
  its own (see "The plug-in repositories' bundles" below).

``tools/license/source-archive.sh`` does the work, in three steps:

#. **Every package build** (CI and local, weekly, release) runs ``collect``
   (from ``build-*-installer.sh``): it writes the package's ``SOURCES.txt``
   and its manifest, ``docs/sources/SOURCES-MANIFEST.txt`` (macOS:
   ``Contents/Resources/sources``). macOS and Windows list the MacPorts ports
   and MSYS2 packages that own the bundled binaries; a bundled library or
   framework binary that nothing owns (outside the prefix, or under it
   without an owner, such as a module installed with pip) is an ``unmapped``
   line, which the next step refuses. Linux lists every source of the SDK,
   but doesn't check where each bundled library comes from: a library bundled
   from outside the SDK (a system package of the SDK image) is not detected.
   Today those are all under permissive licences.
#. **The maintainer stages and uploads the sources** after each weekly or
   on-demand (``workflow_dispatch``) package run that publishes packages to
   ``natron_testing`` and ``natron-weekly`` (every Sunday for the weekly
   runs), and for a release before it is announced; after each SDK archive
   is published too. These packages are published by CI as before, so their
   source follows them by a few hours, on the same day. On the extracted
   packages (their ``docs/sources``)::

      tools/license/source-archive.sh stage -n <Natron clone> -o /tmp/src-stage \
          -u <user> <dir of each package's sources>...

   It reads the mirror's listing (read-only, ``rsync --list-only``), downloads
   only what the mirror doesn't have, checks each sha256, makes the archives,
   checks that every file is below SourceForge's 10 GB per-file limit (larger
   files are not mirrored and can't be downloaded), and prints the two
   ``rsync --ignore-existing`` commands that upload them. Run them, then the
   ``check`` command it prints. Nothing is uploaded by CI: the account is the
   maintainer's. Stage on the day: MacPorts and MSYS2 move on, and an MSYS2
   source package that is gone from ``repo.msys2.org`` can't be staged any
   more.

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
   then reuses): stage it on the day the image is built, after ``git -C
   <Natron clone> fetch origin <commit>``, while the branch still has it. For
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
#. **Clean-up.** A ``Natron-<commit>`` folder stays as long as any package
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
          # the Linux SDK images: the commit in the label of each <hash>-<arch> image;
          # an image without the label is an error
          img=ghcr.io/natrongithub/natron-sdk-rockylinux9
          gh api --paginate /orgs/NatronGitHub/packages/container/natron-sdk-rockylinux9/versions \
              --jq '.[].metadata.container.tags[]' | grep -E '^[0-9a-f]{16}-(amd64|arm64)$' > "$d/image-tags"
          while read -r t; do
              l=$(docker buildx imagetools inspect "$img:$t" --format '{{ index .Image.Config.Labels "org.natrongithub.sdk.sources" }}')
              c=$(sed -n -E 's|.*/Natron-([0-9a-f]{40})/$|\1|p' <<< "$l")
              [ -n "$c" ] || { echo "Error: $img:$t has no org.natrongithub.sdk.sources label" >&2; exit 1; }
              echo "$c"
          done < "$d/image-tags" > "$d/images"
          count "$d/images" "the SDK images"
          # the plug-in repositories' bundles: the commit in each <build>.SOURCES.txt of their
          # releases, the commit in the name of each dated asset (<YYYYMMDD>-<sha>), and the
          # commit of each published release's tag (a draft's tag may not exist yet). An archive
          # that no <build>.SOURCES.txt covers (its name without its extension is <build>, or
          # <build>-<part> where <part> is not a date) is listed, not an error: every published
          # bundle needs one, or is deleted from its release
          for r in openfx-io openfx-arena openfx-gmic openfx-misc; do
              gh release list -R "NatronGitHub/$r" --limit 1000 --json tagName,isDraft \
                  --jq '.[] | "\(.tagName) \(.isDraft)"' > "$d/$r.tags"
              while read -r t draft; do
                  [ "$draft" = true ] || gh api "repos/NatronGitHub/$r/commits/$t" --jq .sha
                  gh release view "$t" -R "NatronGitHub/$r" --json assets --jq '.assets[].name' > "$d/$r.assets"
                  sed -E -n 's/.*-[0-9]{8}-([0-9a-f]{7,40})([.-].*)?$/\1/p' "$d/$r.assets"
                  sed -n 's/\.SOURCES\.txt$//p' "$d/$r.assets" > "$d/$r.builds"
                  sed -n -E 's/\.(zip|tar\.gz|tar\.xz|7z|dmg)$//p' "$d/$r.assets" | while read -r a; do
                      awk -v a="$a" '$0 == a || (index(a, $0 "-") == 1 && substr(a, length($0) + 2) !~ /^[0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]/) { found = 1 }
                          END { exit !found }' "$d/$r.builds" ||
                          echo "Warning: $r $t: $a has no SOURCES.txt" >&2
                  done
                  if [ -s "$d/$r.builds" ]; then
                      gh release download "$t" -R "NatronGitHub/$r" -p '*.SOURCES.txt' -D "$d/plugin-$r-$t" > /dev/null
                  fi
              done < "$d/$r.tags" > "$d/plugins-$r"
          done
          for f in "$d"/plugin-*/*.SOURCES.txt; do
              [ -f "$f" ] || continue
              c=$(sed -n -E '1s/.*, commit ([0-9a-f]{40}), .*/\1/p' "$f")
              [ -n "$c" ] || { echo "Error: $f gives no commit" >&2; exit 1; }
              echo "$c"
          done | cat - "$d"/plugins-* > "$d/plugins"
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
   it from the package's versions once no branch builds with its hash. A
   macOS SDK archive published without them can only be deleted (its
   sources can be listed only where it was provisioned). For a Linux SDK archive or a zip published without them,
   either delete it, or run ``collect -S`` at the commit that
   built it (step 2: the ``commit`` line of the Linux archive's
   ``natron-sdk.txt``, the run of ``build_pacman_repo.yml`` for a zip) and
   upload its two files with ``sdk_release.sh upload``. Adding them moves the
   archive's date, which is the newest of its assets' upload dates: the
   retention rule then counts it as a new archive.

The plug-in repositories' bundles
---------------------------------

openfx-io, openfx-arena, openfx-gmic and openfx-misc also publish bundles of
their own: weekly zips on their ``natron_testing`` release, and openfx-misc
its releases. They are GPL-2.0-or-later and bundle, or compile in, code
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
  updating them first, and installs the package repository from the same
  Natron checkout as ``-n``: ``collect`` finds the sources of Natron's own
  MSYS2 packages through that checkout's ``tools/MINGW-packages``, and takes
  MSYS2's source package for a package of another version.
- A bundle built without Natron's SDK (MSVC, a distribution's packages)
  gives ``-N``: no package is listed, and every bundled library is
  ``unmapped`` unless an ``-x`` expression matches it (a library whose
  licence needs no source, such as Microsoft's ``vcomp140.dll``). On Linux,
  a plug-in bundle needs ``-K`` or ``-N``.
- A source that the build downloads (G'MIC's tarball, CImg's ``CImg.h``),
  and the source of a library that it links statically (zlib and libpng in
  openfx-gmic), are given with ``-f``, a file of
  ``<name><TAB><sha256><TAB><urls>[<TAB><size>]`` lines; a git tree that it
  builds from (a vcpkg checkout) with ``-g``. The sha256 is that of the file
  that the build used. The name is its path on the mirror, whose files never
  change content, so it carries the version (``gmic_<version>.tar.gz``, or a
  folder ``<name>/<commit>/``, as ``CImg/<commit>/CImg.h``), and
  ``collect`` refuses the folders of the other sources (``git/``,
  ``MacPorts/``, ``MSYS2*``, ``sha256-*``, the packages' folders).
- ``check-static-lgpl.sh`` runs on the bundle before it is stripped.
- The bundle's licence notices give the GPL-3.0 text and, for each
  LGPL-2.1-only library (Cairo, mpg123), the line of
  ``tools/license/components/README.md`` that conveys it under GPL-3.0, as
  Natron's packages do (``collect_bundled_licenses.sh`` copies them): the
  rules above, which allow the source on SourceForge, hold for the bundles
  only then.

The bundle's archive has ``SOURCES.txt`` at its root and the ``collect -o``
directory as ``sources/``. Its release has the same ``SOURCES.txt`` next to
it, as ``<build>.SOURCES.txt``, where ``<build>`` is the archive's name
without its extension; the other archives of the same build (a debug
symbols archive, a plug-in packaged alone), named ``<build>-<part>`` where
``<part>`` doesn't start with a date, share it. The clean-up above reads these files, and lists every archive that none
covers: a bundle published without its ``SOURCES.txt`` (one built before
its repository did this, a test bundle of a job that doesn't) is deleted
from its release, as soon as it is published or by the maintainer. On
``natron_testing``, ``weekly_release.yml`` uploads it from the same
artifact as the zip (its ``files`` globs, ``*`` by default, must match it);
its name, ``<prefix><date>-<sha>.SOURCES.txt``, makes it part of the zip's
build for the 30-day retention (``sdk_release.sh prune``), so that the two
are deleted together.

The maintainer stages each repository's bundles with Natron's, on the same
days: download the archives of a commit, extract their ``sources/``
directories, and give them to ``stage``, with ``-n`` a clone of that
plug-in repository that has the commit (one ``stage`` per repository and
commit; for a run on a branch, ``git -C <clone> fetch origin <commit>``
first)::

   tools/license/source-archive.sh stage -n <openfx-io clone> -o /tmp/src-stage-io \
       -u <user> <the sources/ of each openfx-io bundle>...

It makes ``<repo>-<commit>-src.tar.xz`` (the plug-in repository with its
submodules), and archives Natron's tree as ``git/Natron-<commit>.tar.xz``,
for the Natron commit of the bundle's scripts and for its SDK's: a copy of
a tree that a ``Natron-<commit>-src.tar.xz`` may also hold, which ``prune``
never deletes (it is an upstream file of the mirror, see "Rules"). A
``<repo>-<commit>/`` folder stays as long as a bundle of that commit is
published: ``prune`` deletes it otherwise, and never touches a folder
without a manifest.
