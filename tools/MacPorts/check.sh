#!/bin/bash
# Check Natron's MacPorts overlay (this directory) against upstream MacPorts.
#
# usage: ./check.sh [-a|--all]
#
# For each overlay port, by default only the ports that are installed (use
# -a/--all to check every overlay port), report what ../check_overlays.py
# --macports-tree reports against this ports tree, with the commands that fix
# it (the rules are only there; the weekly overlay check runs them on a clone
# of upstream):
# - a stale port: Portfile.orig or a files/ entry differs from upstream's (the
#   overlay must be reintegrated, see the printed command);
# - pinned ports (a PINNED file in the port directory, see below) keep their
#   Portfile: only Portfile.orig and Portfile.patch follow upstream. The
#   versions are reported, and "upstream caught up: unpin" when a port pinned
#   ahead of upstream has been reached or overtaken by upstream;
# - a port without Portfile.orig of which upstream now has a port of the same
#   name; the ports past their VFX Reference Platform cap.
# Then, what needs the local install and tree:
# - "is unused": files/ entries whose name doesn't appear in the port's
#   Portfile and that upstream doesn't ship either. This is a name search: a
#   file referenced only through a variable (patch-${version}.diff, a foreach
#   over a list) is reported too, so read the Portfile before removing it.
# A port counts as installed if its name or one of its subports is installed.
# For aqua/qt5, whose subports other than qtbase and qttools (built here, with KDE's patches) come
# from MacPorts' binary archives, report a
# Natron patchfile that is neither for qtbase nor listed as build-only (see the Portfile).
# For the whole overlay, also report port directories without a Portfile
# (MacPorts ignores them; a directory with a README.md is assumed to be kept
# on purpose), and whether /opt/MacPorts-Natron (or $MACPORTS_NATRON), the
# copy that MacPorts reads, differs from this tree.
#
# PINNED files: the first line is the kind of pin, the second line why.
# - "ahead": our Portfile has a newer version than upstream; unpin it (delete
#   PINNED, take upstream's Portfile, keep Natron's changes in Portfile.patch,
#   drop patches that upstream integrated) as soon as upstream catches up.
# - "older": our Portfile is held at an older version until the reason is gone.
#
# On a ports tree older than some Portfile.orig files (port selfupdate not run since they were
# copied), the first line says so and no commands are printed: the tree is one snapshot, so the
# other differences may come from its age too, and their commands would go back.
#
# All comparisons are by content, not by date, so the result doesn't depend on
# when the files were checked out. Nothing is modified. The printed commands
# are relative to this directory (tools/MacPorts).
# Exit status: 0 if nothing needs action, 1 if something does, 2 on usage or
# environment errors (no upstream ports tree, `port` missing or failing,
# check_overlays.py failing: it needs python3, 3.9 or later).

set -u # Treat unset variables as an error when substituting.
cd "$(dirname "$0")" || exit 2

all=no
for arg in "$@"; do
    case "$arg" in
        -a|--all) all=yes ;;
        -h|--help) sed -n '2,/^$/{/^#/p;}' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "usage: $0 [-a|--all]" >&2; exit 2 ;;
    esac
done

# upstream ports tree: the one of the [default] source in sources.conf
# (e.g. rsync://rsync.macports.org/macports/release/tarballs/ports.tar.gz or
# https://distfiles.macports.org/ports.tar.gz), else the first one found
ports=
default_src=$(awk '!/^[[:space:]]*#/ && /\[default/ {print $1; exit}' /opt/local/etc/macports/sources.conf 2>/dev/null || true)
if [ -n "$default_src" ]; then
    d="/opt/local/var/macports/sources/$(echo "$default_src" | sed -e 's@^[a-z]*://@@' -e 's@\.tar\.gz$@@')"
    [ -d "$d" ] && ports="$d"
fi
if [ -z "$ports" ]; then
    for d in /opt/local/var/macports/sources/rsync.macports.org/macports/release/tarballs/ports /opt/local/var/macports/sources/rsync.macports.org/release/tarballs/ports /opt/local/var/macports/sources/distfiles.macports.org/ports; do
        if [ -d "$d" ]; then ports="$d"; break; fi
    done
    if [ -n "$ports" ]; then
        echo "warning: the ports tree of the [default] source (${default_src:-none}) was not found, using $ports, which may be out of date: run 'sudo port selfupdate'" >&2
    fi
fi
if [ -z "$ports" ]; then
    echo "Error: upstream MacPorts ports tree not found (run 'sudo port selfupdate' or 'sudo port sync')" >&2
    exit 2
fi

status=0
need_action() {
    echo "$*"
    status=1
}

# names of the installed ports (checked only unless --all)
installed=
if [ "$all" = no ]; then
    if ! command -v port > /dev/null; then
        echo "Error: 'port' not found in PATH (or use --all)" >&2
        exit 2
    fi
    if ! installed=$(port -q installed 2>&1); then
        echo "Error: 'port -q installed' failed (or use --all):" >&2
        echo "$installed" >&2
        exit 2
    fi
    installed=$(echo "$installed" | awk '{print $1}' | sort -u)
fi

# is_installed PORTFILE NAME: the port, or one of the subports declared in its
# Portfile (literal names, or ${name}-... patterns such as the qt5 modules)
is_installed() {
    echo "$installed" | grep -q -x -F -- "$2" && return 0
    local s
    for s in $(awk '$1 == "subport" {print $2}' "$1" | tr -d '{}' | sort -u); do
        case "$s" in
            '$name'-*) echo "$installed" | grep -q -F -- "$2-" && return 0 ;;
            *'$'*) ;;
            *) echo "$installed" | grep -q -x -F -- "$s" && return 0 ;;
        esac
    done
    return 1
}

checked=0
skipped=0
ports_checked=()
for p in $(find . -name Portfile -not -path './skills/*' | sed 's@^\./@@' | sort); do
    d=$(dirname "$p")
    name=$(awk '$1 == "name" {print $2; exit}' "$p")
    case "$name" in
        ''|*'$'*|*'['*) name=$(basename "$d") ;;
    esac
    if [ "$all" = no ] && ! is_installed "$p" "$name"; then
        skipped=$((skipped + 1))
        continue
    fi
    checked=$((checked + 1))
    ports_checked+=("$d")
done

# the rules against upstream (stale and pinned ports, files/ entries, ports that appeared
# upstream, the VFX Reference Platform caps), with the commands that fix them: ../check_overlays.py,
# which the weekly overlay check runs on a clone of upstream
# On a ports tree older than the overlay's Portfile.orig files, it prints a warning first and no
# commands (they would go back); the "is unused" check below prints none either then.
tree_older=no
if [ ${#ports_checked[@]} -gt 0 ]; then
    args=()
    for d in "${ports_checked[@]}"; do args+=(--port "$d"); done
    out=$(python3 ../check_overlays.py --macports-tree "$ports" "${args[@]}")
    rc=$?
    [ -n "$out" ] && echo "$out"
    case $rc in
        0) ;;
        1) status=1 ;;
        *) echo "Error: ../check_overlays.py --macports-tree failed" >&2; exit 2 ;;
    esac
    case "$out" in "warning: the ports tree is older than the overlay"*) tree_older=yes ;; esac
fi

# files/ entries that nothing uses (name search, see the header)
for d in ${ports_checked[@]+"${ports_checked[@]}"}; do
    p=$d/Portfile
    if [ -d "$d/files" ]; then
        for q in $(cd "$d" && find files -type f | sort); do
            grep -q -F -- "$(basename "$q")" "$p" && continue
            [ -f "$ports/$d/$q" ] && continue
            need_action "$d/$q is unused: its name doesn't appear in $p and upstream doesn't ship it (check the Portfile before removing it)"
            [ "$tree_older" = yes ] || echo "\$ git rm $d/$q"
        done
    fi
done

# port directories without a Portfile (MacPorts ignores them)
for d in $(find . -mindepth 2 -maxdepth 2 -type d -not -path './skills*' | sed 's@^\./@@' | sort); do
    [ -f "$d/Portfile" ] && continue
    if [ -f "$d/README.md" ]; then
        echo "note: $d has no Portfile (kept on purpose, see $d/README.md)"
    else
        need_action "$d has no Portfile: MacPorts ignores it; remove it or restore its Portfile"
    fi
done

# aqua/qt5 installs its subports other than qtbase and qttools from MacPorts' binary archives
# (natron_archive_subports in its Portfile): a Natron patch on one of them would be lost. Every
# patchfile that Portfile.patch adds must be for qtbase (patch-qtbase-*, always built here) or
# listed in natron_archive_build_only_patches (a patch that only changes the build, not the result).
# Not detected (the same list as in the Portfile comment): configure arguments, variants,
# revisions, build settings, and patch files whose names are built from variables.
qt5=aqua/qt5
if [ -f "$qt5/Portfile.patch" ]; then
    build_only=$(sed -n 's/^set natron_archive_build_only_patches {\(.*\)}$/\1/p' "$qt5/Portfile")
    # every patch file named on a line that Portfile.patch adds: a patchfiles-append line, its
    # continuation lines, or a line added to an upstream patchfiles list; not a comment line, which
    # may name an upstream patch
    for q in $(grep '^+[^+]' "$qt5/Portfile.patch" | grep -v '^+[[:space:]]*#' | grep -oE '[A-Za-z0-9_.+-]+\.(diff|patch)' | grep -v '^Portfile\.patch$' | sort -u); do
        case "$q" in patch-qtbase-*) continue ;; esac
        case " $build_only " in *" $q "*) continue ;; esac
        need_action "$qt5: Natron patch $q may apply to a subport installed from MacPorts' archives (natron_archive_subports): bump that subport's revision, remove it from natron_archive_subports, or add $q to natron_archive_build_only_patches if it only affects the build"
    done
fi

# the copy that MacPorts reads
mp=${MACPORTS_NATRON:-/opt/MacPorts-Natron}
if [ -d "$mp" ]; then
    stale=$(diff -rq -x 'PortIndex*' -x '.*' . "$mp" 2> /dev/null)
    if [ -n "$stale" ]; then
        # the scripts and docs at the top of the overlay don't change what MacPorts builds
        ports_stale=$(echo "$stale" | grep -v -E "^(Files|Only in) (\./|\.: |$mp/|$mp: )(README[^/ ]*|[^/ ]*\.sh|skills)( |$|/|:)")
        if [ -n "$ports_stale" ]; then
            need_action "$mp differs from this tree: MacPorts would use other Portfiles or files. Run ./sync.sh from an up-to-date checkout (differences: $(echo "$ports_stale" | wc -l | tr -d ' '))"
            echo "$ports_stale" | head -10
        else
            echo "note: only the overlay's scripts or docs differ in $mp (the ports are the same); ./sync.sh would update them"
        fi
    fi
else
    need_action "$mp doesn't exist: run ./sync.sh (see INSTALL_MACOS.md)"
fi

if [ "$all" = no ]; then
    echo "checked $checked installed overlay ports ($skipped not installed; use --all to check them too)"
else
    echo "checked $checked overlay ports"
fi
exit $status
