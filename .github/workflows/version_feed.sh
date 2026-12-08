#!/bin/bash
# Write an update feed of Natron's update check (VersionFeed::parse() in Engine/AppInstance.cpp) to stdout:
# LATEST_VERSION.txt for a stable release (release_feed.yml), LATEST_WEEKLY-<os>-<arch>.txt for a weekly build
# (publish_weekly.sh). Natron 2.5 and older read the same lines, except Build date and Git commit, which they skip.
#
#   version_feed.sh SRC STATUS BUILD_NUMBER DATE COMMIT
#
# SRC: the Natron source tree, whose Global/Macros.h gives the version (MAJOR.MINOR.REVISION); STATUS: the
# NATRON_DEVELOPMENT_STATUS of the build (Release, Snapshot); DATE: YYYYMMDD (UTC); COMMIT: the full Natron commit.
set -euo pipefail

[ $# = 5 ] || { sed -n '2,/^set -e/{/^#/p;}' "$0"; exit 2; }
src=$1 status=$2 number=$3 date=$4 commit=$5
case $status in
Release | Snapshot) ;;
*) echo "version_feed.sh: STATUS is Release or Snapshot, not '$status'" >&2; exit 2 ;;
esac
[[ $number =~ ^[0-9]+$ ]] || { echo "version_feed.sh: BUILD_NUMBER '$number' is not a number" >&2; exit 2; }
[[ $date =~ ^[0-9]{8}$ ]] || { echo "version_feed.sh: DATE '$date' is not YYYYMMDD" >&2; exit 2; }
[[ $commit =~ ^[0-9a-f]{40}$ ]] || { echo "version_feed.sh: COMMIT '$commit' is not a full commit" >&2; exit 2; }

# as tools/jenkins/release-ref.sh's natron_tree_version: #define NATRON_VERSION_MAJOR NATRON_VERSION_MAJOR_26,
# then #define NATRON_VERSION_MAJOR_26 2
f=$src/Global/Macros.h
version=
for part in MAJOR MINOR REVISION; do
    macro=$(sed -n "s/^#define NATRON_VERSION_${part} \(NATRON_VERSION_${part}_[0-9][0-9]*\).*/\1/p" "$f" | head -n 1)
    n=${macro:+$(sed -n "s/^#define ${macro} \([0-9][0-9]*\).*/\1/p" "$f" | head -n 1)}
    [ -n "$n" ] || { echo "version_feed.sh: no NATRON_VERSION_$part in $f" >&2; exit 1; }
    version=${version:+$version.}$n
done

cat << EOT
#This file contains raw data compared directly with what can be found in Global/Macros.h for version checking
File version: 1
Software version: $version
Development status: $status
Build number: $number
Build date: $date
Git commit: $commit
EOT
