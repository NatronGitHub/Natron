#!/bin/bash
# Runs INSIDE a tart macOS VM: natron-sdk.sh create and update run it. Builds poppler without
# MacPorts' legacy support, as the GitHub SDK builds do.
#
# Why: on macOS 14 (darwin 23) the poppler Portfile asks for the legacysupport PortGroup
# (newest_darwin_requires_legacy 23), which links libMacportsLegacySupport and MacPorts' libc++
# in /opt/local/lib/libcxx. The DMG's licence check fails on the first: it has no entry in
# tools/license/bundled-libraries.txt, and can't have one under the APSL 2.0. The second would be
# a second C++ runtime in the DMG, next to the system's. Neither is needed on macOS 14: the
# library provides nothing there, and only poppler's GPGME signature backend, which the
# overlay's poppler doesn't build, needs a newer libc++. provision.sh gives poppler options that
# turn it off only with MP_PLATFORM (a runner newer than the target), and it is part of the macOS
# SDK key, as is the overlay, which the SDK freeze keeps unchanged: hence this separate script,
# until the next SDK rebuild moves the setting into provision.sh or the overlay Portfile (#2976).
#
# Usage: poppler-no-legacysupport.sh portfile   after each sync of tools/ into the VM, before
#            provision.sh: turns the legacy support off in the VM's copy of the overlay's poppler
#            Portfile, which provision.sh's sync step publishes, so that every build of poppler
#            in the VM (libs, update) is made without it
#        poppler-no-legacysupport.sh check      after provision.sh: fails if poppler is not
#            installed, or if one of its files links libMacportsLegacySupport or MacPorts' libc++
# Log: ~/provision-logs/poppler-no-legacysupport.log
set -euo pipefail
export PATH=/opt/local/bin:/opt/local/sbin:/usr/bin:/bin:/usr/sbin:/sbin
PORTFILE=$HOME/Documents/third_party/Natron/tools/MacPorts/graphics/poppler/Portfile
LOG=$HOME/provision-logs/poppler-no-legacysupport.log

# the settings of provision.sh's MP_PORT_OPTIONS for poppler, in its Portfile
portfile() {
    sed -i '' -E \
        -e 's/^(legacysupport\.newest_darwin_requires_legacy[[:space:]]+)[0-9]+[[:space:]]*$/\10/' \
        -e 's/^(legacysupport\.use_mp_libcxx(_headers)?[[:space:]]+)yes[[:space:]]*$/\1no/' "$PORTFILE"
    if ! grep -Eq '^legacysupport\.newest_darwin_requires_legacy[[:space:]]+0$' "$PORTFILE" ||
        grep -Eq '^legacysupport\.use_mp_libcxx(_headers)?[[:space:]]+yes' "$PORTFILE"; then
        echo "Error: $PORTFILE: the legacysupport settings are not where this script expects them; update it"
        grep -n legacysupport "$PORTFILE" || true
        exit 1
    fi
    echo "$PORTFILE: legacy support off"
    grep '^legacysupport\.' "$PORTFILE"
}

check() {
    local f found=""
    if ! port -q installed poppler 2> /dev/null | grep '(active)' > /dev/null; then
        echo "Error: poppler is not installed"
        exit 1
    fi
    # no grep -q in the pipelines: under pipefail its early exit would fail them
    while IFS= read -r f; do
        case $f in /opt/local/lib/*.dylib|/opt/local/bin/*) ;; *) continue ;; esac
        [ -f "$f" ] && [ ! -L "$f" ] || continue
        if otool -L "$f" | grep -E 'libMacportsLegacySupport|/opt/local/lib/libcxx/' > /dev/null; then
            found="$found $f"
        fi
    done < <(port -q contents poppler | awk '{print $1}')
    if [ -n "$found" ]; then
        echo "Error: poppler links libMacportsLegacySupport or MacPorts' libc++:$found"
        echo "(an image made before natron-sdk.sh turned the legacy support off: in the -wip VM, rebuild poppler with 'sudo port -n -s upgrade --force poppler', uninstall macports-libcxx and legacy-support if 'port dependents' lists nothing for them, and resume with 'natron-sdk.sh create')"
        exit 1
    fi
    echo "poppler links neither libMacportsLegacySupport nor MacPorts' libc++"
}

case "${1:-}" in
portfile|check)
    mkdir -p "$(dirname "$LOG")"
    echo "===== $(date '+%F %T') $1" >> "$LOG"
    "$1" 2>&1 | tee -a "$LOG"
    ;;
*) sed -n 16,22p "$0"; exit 2 ;;
esac
