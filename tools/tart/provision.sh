#!/bin/bash
# Runs INSIDE a macOS tart VM (cirruslabs image, user "admin" with passwordless sudo).
# Installs the Natron MacPorts SDK (same procedure as INSTALL_MACOS.md); its build step runs
# build-dmg.sh, which builds Natron.
# Driven from the host by natron-sdk.sh (image) and natron-build.sh (builds).
#
# Expects (synced from the host by tart-common.sh):
#   ~/Documents/third_party/Natron           Natron checkout (overlay + jenkins scripts)
#   ~/Documents/third_party/osmesa-install   osmesa-install checkout
#
# Usage: provision.sh [STEP...]   (default: all SDK steps; finished steps are skipped)
#   SDK steps: disk nobrew clt macports macports_conf overlay sync pins osmesa compiler tools libs python_qt
#              dmgtools rebuild_target fixups
#   env:       REDO="step..." re-runs steps already marked done; PROXY=socks5h://... for internet access
#              SDK_FLAVOUR=qt5 (default: Qt 5.15, PySide2, Python 3.11) or qt6 (Qt 6.12, PySide6,
#              Python 3.13): the flavour of the SDK, which never changes in an existing SDK
#              BUNDLE_ONLY_REBUILD=1: on a macOS newer than the target (GitHub's macos-15 runners),
#              install from MacPorts' binary archives of the target's macOS (MP_PLATFORM), and
#              rebuild from source only the ports whose files go into the DMG and are still built
#              for a newer macOS (bundled_ports), not the build tools; "update" upgrades only
#              those, and a broken build tool is rebuilt once from source (step_rebuild_target)
#   others:    sync (re-publish the overlay), update (refresh an existing SDK), cleanup (shrink the image), build (build Natron)
# Logs:  ~/provision-logs/<step>.log ; done markers in ~/provision-logs/<step>.done
set -euo pipefail

# This script changes the machine it runs on: it removes Homebrew and the Command Line Tools,
# sets the system proxy, rewrites ~/.zprofile and the git configuration. Refuse to run anywhere
# but in a tart VM driven by natron-sdk.sh/natron-build.sh (vm_start writes /tmp/natron-tart-id),
# or on a throw-away GitHub-hosted runner (.github/workflows/macos_sdk.yml).
if [ "${GITHUB_ACTIONS:-}" = true ] && [ "${RUNNER_ENVIRONMENT:-}" = github-hosted ]; then
    :
elif [ "$(sysctl -n kern.hv_vmm_present 2> /dev/null)" != 1 ] ||
       { [ "$(id -un)" != admin ] && [ ! -f /tmp/natron-tart-id ]; }; then
    echo "provision.sh: not in a Natron tart VM (kern.hv_vmm_present != 1, or neither user admin nor /tmp/natron-tart-id): refusing to run" >&2
    exit 1
fi

SRC=$HOME/Documents/third_party
NATRON=$SRC/Natron
OSMESA_SRC=$SRC/osmesa-install
WORKSPACE=$HOME/Development/workspace
LOGDIR=$HOME/provision-logs
MACPORTS_VERSION=2.12.7
JOBS=${MKJOBS:-$(sysctl -n hw.ncpu)}
BUNDLE_ONLY_REBUILD=${BUNDLE_ONLY_REBUILD:-0}
# Oldest macOS supported by Natron's macOS release, and the Command Line Tools of the SDK image:
# tools/jenkins/macos-release.sh. The SDK image runs that macOS itself, with the Command Line
# Tools and their macOS 14 SDK, so MacPorts' binary archives (built for the macOS they were made
# on) can be used. Every port (their dylibs are bundled), OSMesa/LLVM and Natron itself are built
# for it (step_build passes it to build-dmg.sh as NATRON_MACOS_MIN, see tools/jenkins/common.sh).
# shellcheck source=../jenkins/macos-release.sh
. "$NATRON/tools/jenkins/macos-release.sh"
macos_target=$NATRON_MACOS_RELEASE_MIN
CHECK_MINOS=$NATRON/tools/tart/check-minos.sh
export PATH=/opt/local/bin:/opt/local/sbin:$PATH

os_major=$(uname -r | cut -d. -f1)
if   [ "$os_major" -ge 25 ]; then clang_version=22
elif [ "$os_major" -ge 24 ]; then clang_version=18
elif [ "$os_major" -gt 10 ]; then clang_version=17
else                              clang_version=11; fi

# BUNDLE_ONLY_REBUILD=1 on a macOS newer than $macos_target (GitHub's macOS 15 runners): install
# MacPorts' binary archives of $macos_target's Darwin (darwin_23 for macOS 14), which are built
# for it (minos 14.0, with the Command Line Tools' macOS 14 SDK), rather than those of the runner's
# macOS, which would then have to be rebuilt from source. MacPorts takes the platform of the
# archive names and of the registry from the port options os.major and os.version
# (macports-base src/port1.0/portmain.tcl, whose defaults come from uname; portutil.tcl
# _get_compatible_platform and get_portimage_name), and port(1)'s key=value options take
# precedence over the Portfile and apply to the port's dependencies (macports.tcl mportdepends).
# macports.conf can't set them: mp_args adds them after every port name of an install, upgrade or
# archivefetch, which all go through $PORT (port_retry, prefetch_archives). A port command that
# installs without them registers the runner's platform: step_fixups fails on it
# (registry_platform_check). Not a documented MacPorts use (it is described in
# https://trac.macports.org/ticket/73978): check it again on every MACPORTS_VERSION bump.
# os.version: macOS 14.6 and later are Darwin 23.6 (the archives record 23.6.0).
MP_PLATFORM=()
target_darwin=$(( ${macos_target%%.*} + 9 ))
if [ "$BUNDLE_ONLY_REBUILD" = 1 ] && [ "$os_major" -gt "$target_darwin" ]; then
    MP_PLATFORM=("os.major=$target_darwin" "os.version=$target_darwin.6.0")
fi

# Downloads retry transient network errors (a DNS failure, a reset connection, an HTTP 5xx).
# --retry-all-errors needs curl 7.71 (macOS 12 and later); output goes to files (-o), which curl
# truncates before a retry, never to a pipe, where a retry would append a second copy.
CURL_RETRY=(--retry 5 --retry-delay 10 --retry-all-errors)

# Internet access through the SOCKS proxy provided by the host's SSH connection, if any
# (curl, git, MacPorts and osmesa-install all honor ALL_PROXY; sudo needs it passed explicitly).
PROXY=${PROXY:-}
if [ -n "$PROXY" ]; then
    export ALL_PROXY=$PROXY all_proxy=$PROXY NO_PROXY=localhost,127.0.0.1
    SUDO="sudo env ALL_PROXY=$PROXY NO_PROXY=localhost,127.0.0.1"
else
    SUDO=sudo
fi
HTTP_PROXY_PORT=8118

# The tart-only layer: what only the tart VMs need, installed on top of the SDK when it is first
# needed, in the VM that needs it (a clone of the SDK image), never in the SDK itself, which the
# GitHub runners share. Only with a proxy (PROXY, which tart-common.sh's vm_provision always sets).
# - privoxy, the HTTP->SOCKS proxy of start_http_proxy: without its default +https_inspection,
#   which links OpenSSL (privoxy 4.2.0's openssl.c doesn't build against the overlay's OpenSSL 4).
#   Built from source (no binary archive: GPL-2 with OpenSSL, or a non-default variant).
tart_layer() {
    [ -n "$PROXY" ] || return 0
    command -v privoxy > /dev/null || $PORT install privoxy -https_inspection
}

# pip can't use a SOCKS proxy (bug in its vendored urllib3), but it handles HTTP proxies:
# run privoxy on the guest's loopback, forwarding to the SOCKS proxy, for the build scripts' pip.
start_http_proxy() {
    [ -n "$PROXY" ] || return 0
    tart_layer
    if ! nc -z 127.0.0.1 $HTTP_PROXY_PORT 2> /dev/null; then
        local socks=${PROXY#*://}
        mkdir -p "$HOME/.privoxy"
        printf 'listen-address 127.0.0.1:%s\nforward-socks5t / %s .\ntoggle 0\nenable-remote-toggle 0\nenable-edit-actions 0\n' \
            "$HTTP_PROXY_PORT" "$socks" > "$HOME/.privoxy/config"
        privoxy --no-daemon "$HOME/.privoxy/config" > "$HOME/.privoxy/log" 2>&1 &
        sleep 2
    fi
    export http_proxy=http://127.0.0.1:$HTTP_PROXY_PORT https_proxy=http://127.0.0.1:$HTTP_PROXY_PORT
    export HTTP_PROXY=$http_proxy HTTPS_PROXY=$https_proxy
}
PORT="port_retry"
# The arguments of a port command, with MP_PLATFORM after each port name (and pseudo-port, e.g.
# rdepof:) of an install, upgrade or archivefetch, in MP_ARGS: port(1) attaches a key=value option
# to the port name before it.
mp_args() {
    local a e action=""
    MP_ARGS=()
    for a in "$@"; do
        MP_ARGS+=("$a")
        [ ${#MP_PLATFORM[@]} -gt 0 ] || continue
        if [ -z "$action" ]; then
            case $a in install|upgrade|archivefetch) action=$a ;; esac
            continue
        fi
        case $a in
            -*|+*|@*|*=*) ;;
            # (MP_PORT_OPTIONS: the options of some ports, below)
            *) MP_ARGS+=("${MP_PLATFORM[@]}")
               for e in ${MP_PORT_OPTIONS[@]+"${MP_PORT_OPTIONS[@]}"}; do
                   # shellcheck disable=SC2206 # one word per option
                   if [ "${e%% *}" = "$a" ]; then MP_ARGS+=(${e#* }); fi
               done ;;
        esac
    done
}
# With MP_PLATFORM, the options of some ports, after their name ("port option..."); port(1)'s
# key=value options take precedence over the Portfile's (portutil.tcl handle_option, user_options):
# - poppler: a port whose Portfile needs MacPorts' legacy support on darwin 23 (its legacysupport
#   PortGroup's newest_darwin_requires_legacy) would link libMacportsLegacySupport, whose Apple
#   files are under the APSL 2.0, and compile against MacPorts' libc++ headers: poppler 26.12
#   (macports-ports e39186eb0d, for the C++23 that macOS 14's own libc++ headers lack). It is built
#   from source here anyway (poppler -boost is not the default variant): build it as on the
#   runner's macOS, with its Xcode's libc++ headers for $macos_target, whose availability markup
#   fails the build on a library feature that $macos_target lacks.
# - ImageMagick7: its +natron variant blacklists Apple clang (OpenMP), and MacPorts' compiler
#   fallback for darwin 23 then picks macports-clang-17, which pulled clang-17 and llvm-17 (900 MB,
#   used by nothing else) into the SDK next to step_compiler's clang-$clang_version: build it
#   with the latter.
MP_PORT_OPTIONS=(
    "poppler legacysupport.newest_darwin_requires_legacy=0 legacysupport.use_mp_libcxx=no legacysupport.use_mp_libcxx_headers=no"
    "ImageMagick7 configure.compiler=macports-clang-$clang_version"
)
# The outdated ports, by version: "port outdated" also lists a port whose registered platform
# (darwin 23, MP_PLATFORM) is not the system's, with the reason "(platform darwin 23 != darwin
# 24)", which these lines leave out (port.tcl compares with the system's os_major, not with the
# option).
outdated_ports() {
    port -q outdated | awk '!/\(platform [a-z]+ [0-9]+ != [a-z]+ [0-9]+\)/ {print $1}'
}
# large downloads through the SOCKS tunnel are sometimes cancelled: retry port commands.
# MacPorts fetches binary archives in the background while it installs other ports, and when
# such a fetch fails it silently builds the port from source (e.g. llvm-18, hours instead of
# seconds): so fetch the archives of the ports to install and of their dependencies first, with
# retries.
# The ports keep their variants: archivefetch leaves a work directory whose variants must match
# the install's (and those of the dependencies are removed afterwards).
prefetch_archives() { # [-n] install|upgrade [-f] port [+variant -variant]...
    local p i expr="" deps=""
    for p in "$@"; do
        case $p in
            -s) return 0 ;;   # built from source
            install|upgrade|-f|-n|--force|--enforce-variants) ;;
            [+-]*) expr="$expr $p" ;;
            *) expr="$expr $p"; deps="$deps rdepof:$p" ;;
        esac
    done
    [ -n "$deps" ] || return 0
    expr="$expr$deps"
    for i in 1 2 3; do
        # shellcheck disable=SC2086
        mp_args archivefetch $expr
        if $SUDO port -N "${MP_ARGS[@]}"; then break; fi
        echo "port archivefetch failed (attempt $i)"
        sleep 10
    done
    # archivefetch leaves work directories with the default variants of the dependencies, and
    # "install" propagates the requested variants to them (e.g. glib2 -x11 to glib2-bootstrap):
    # remove them (the fetched archives stay in MacPorts' incoming directory)
    # shellcheck disable=SC2086
    $SUDO port -q clean --work $expr > /dev/null 2>&1 || true
    return 0   # the install below retries, and builds what has no archive
}
port_retry() {
    local i
    case " $* " in *" install "*|*" upgrade "*) prefetch_archives "$@" ;; esac
    mp_args "$@"
    for i in 1 2 3; do
        $SUDO port -v -N "${MP_ARGS[@]}" && return 0
        echo "port $* failed (attempt $i)"
        sleep 10
    done
    return 1
}
nopy="-python27 -python38 -python39 -python310 -python311 -python312 -python313 -python314"
# The flavour (Python version policy, see INSTALL_MACOS.md section 8; VFX Reference Platform
# CY2027, except Qt 6): qt5, the overlay's qt5 (Qt 5.15) with py311-pyside2 and Python 3.11 (3.10
# is EOL), the SDK of RB-2.6's builds; qt6, MacPorts' qt6 ports (the latest Qt 6.x release, 6.12.1 today) with the
# overlay's py313-pyside6 (MacPorts' PySide6 with only the shipped modules) and Python 3.13, the SDK
# of RB-2.7's Qt 6 builds. pyside: the
# PySide port, its Python module and the generator's name; qtports: the prefix of the Qt ports;
# qtpy: the QtPy wheel (QtPy 2 for PySide6) and its sha256.
SDK_FLAVOUR=${SDK_FLAVOUR:-qt5}
case $SDK_FLAVOUR in
    qt5) pyver=3.11 pyside=pyside2 qtports=qt5- qtpy="1.11.2 83c502973e9fdd7b648d8267a421229ea3d9a0651c22e4c65a4d9228479c39b6" ;;
    qt6) pyver=3.13 pyside=pyside6 qtports=qt6- qtpy="2.4.3 72095afe13673e017946cc258b8d5da43314197b741ed2890e563cf384b51aa1" ;;
    *) echo "provision.sh: SDK_FLAVOUR is qt5 or qt6, not $SDK_FLAVOUR" >&2; exit 2 ;;
esac
pyv=${pyver/./}
# PySide2 or PySide6, shiboken2 or shiboken6
pysidemod=PySide${pyside#pyside}
shiboken=shiboken${pyside#pyside}
# openimageio's python variants: none (its Portfile defaults to the newest Python's). The SDK
# uses its library and oiiotool (build-OSX-installer.sh), never its Python module, whose NumPy
# the DMG doesn't ship either.
oiio_python_variants() {
    echo -python310 -python311 -python312 -python313 -python314
}

# Grow the APFS container to the (possibly enlarged) virtual disk (see tart docs, "disk resizing").
step_disk() {
    yes | sudo diskutil repairDisk disk0 || true
    sudo diskutil apfs resizeContainer disk0s2 0 || true
    df -h /
}

# The cirruslabs base images come with Homebrew (/opt/homebrew, /etc/paths.d/homebrew, and
# "brew shellenv" in ~/.zprofile): MacPorts only, so remove it, keeping the tart guest agent
# (installed by Homebrew, needed by "tart exec"), which only links system libraries.
step_nobrew() {
    local agent=/usr/local/libexec/tart-guest-agent f
    if [ -e /opt/homebrew/bin/tart-guest-agent ]; then
        sudo mkdir -p /usr/local/libexec
        sudo cp "$(readlink -f /opt/homebrew/bin/tart-guest-agent)" "$agent"
        sudo chmod 755 "$agent"
    fi
    for f in /Library/LaunchAgents/org.cirruslabs.tart-guest-agent.plist /Library/LaunchDaemons/org.cirruslabs.tart-guest-daemon.plist; do
        [ -f "$f" ] || continue
        sudo perl -pi -e "s|/opt/homebrew/bin/tart-guest-agent|$agent|; s|:/opt/homebrew/bin||" "$f"
    done
    if grep -q /opt/homebrew /Library/LaunchAgents/org.cirruslabs.tart-guest-agent.plist /Library/LaunchDaemons/org.cirruslabs.tart-guest-daemon.plist 2>/dev/null; then
        echo "the tart guest agent still uses /opt/homebrew"; return 1
    fi
    # the running agent keeps its (deleted) binary until the next boot
    sudo rm -rf /opt/homebrew /etc/paths.d/homebrew "$HOME/.homebrew"
    # ~/.profile is a link to ~/.zprofile: keep its LANG, drop Homebrew, rbenv, node and pnpm
    if [ -f "$HOME/.zprofile" ]; then
        grep -v -E 'brew|HOMEBREW|rbenv|node@|PNPM' "$HOME/.zprofile" > "$HOME/.zprofile.new" || true
        mv "$HOME/.zprofile.new" "$HOME/.zprofile"
    fi
    # git-lfs came from Homebrew
    git config --global --remove-section filter.lfs 2>/dev/null || true
    cat "$HOME/.zprofile"
    if zsh -lc 'command -v brew'; then echo "brew is still on the login PATH"; return 1; fi
    [ ! -e /opt/homebrew ]
}

# The Command Line Tools with the SDK of the target macOS (14), and nothing else (no Xcode):
# CLT $CLT_VERSION has the macOS 14.4 SDK (default) and 13.3, and Apple clang 15.0.0. The base
# image has CLT 16.2 (macOS 15.2 and 14.5 SDKs), which is replaced. softwareupdate installs the
# CLT without an Apple ID when $CLT_FLAG exists; it uses the system proxy settings, set to the
# SOCKS proxy for the duration of the install.
CLT_VERSION=$NATRON_MACOS_CLT_VERSION
CLT_FLAG=/tmp/.com.apple.dt.CommandLineTools.installondemand.in-progress
system_proxy() { # on|off : the system SOCKS proxy (softwareupdate ignores ALL_PROXY); "off" always runs
    local s
    [ -n "$PROXY" ] || [ "$1" = off ] || return 0
    networksetup -listallnetworkservices | tail -n +2 | grep -v '^\*' | while read -r s; do
        if [ "$1" = on ]; then
            local hp=${PROXY#*://}
            sudo networksetup -setsocksfirewallproxy "$s" "${hp%:*}" "${hp##*:}" 2>/dev/null || true
        else
            sudo networksetup -setsocksfirewallproxystate "$s" off 2>/dev/null || true
        fi
    done
}
clt_install() {
    local label
    softwareupdate --list > "$LOGDIR/softwareupdate-list.txt" 2>&1 || true
    cat "$LOGDIR/softwareupdate-list.txt"
    label=$(sed -n "s/^\* Label: \(Command Line Tools for Xcode-$CLT_VERSION\)\$/\1/p" "$LOGDIR/softwareupdate-list.txt" | head -1)
    # Apple offers the CLT for the macOS it runs on and a few older ones: 15.3 on macOS 14, probably
    # not on macOS 15 or later (untested). Without it, see INSTALL_MACOS.md section 1 (the .dmg
    # from developer.apple.com).
    [ -n "$label" ] || { echo "softwareupdate does not offer Command Line Tools $CLT_VERSION on macOS $(sw_vers -productVersion)"; return 1; }
    sudo softwareupdate --install "$label" --verbose || return 1
}
step_clt() {
    local have p sdks
    have=$(pkgutil --pkg-info=com.apple.pkg.CLTools_Executables 2>/dev/null | awk '/^version:/ {print $2}')
    case "$have" in
        "$CLT_VERSION".*) echo "Command Line Tools $have already installed" ;;
        *)
            if [ -n "$have" ] || [ -d /Library/Developer/CommandLineTools ]; then
                echo "removing Command Line Tools $have"
                sudo rm -rf /Library/Developer/CommandLineTools
                for p in $(pkgutil --pkgs | grep '^com\.apple\.pkg\.CLTools_'); do sudo pkgutil --forget "$p"; done
            fi
            system_proxy on
            sudo touch "$CLT_FLAG"
            local rc=0
            clt_install || rc=$?
            system_proxy off
            sudo rm -f "$CLT_FLAG"
            [ "$rc" = 0 ] || return "$rc"
            ;;
    esac
    system_proxy off   # also after an interrupted install
    sudo xcode-select -s /Library/Developer/CommandLineTools
    xcode-select -p
    pkgutil --pkg-info=com.apple.pkg.CLTools_Executables
    # the default SDK is the target macOS's, and there is none for a newer macOS (CLT 15.3 also
    # has 13.3)
    local major=${macos_target%%.*} v
    sdks=$(ls /Library/Developer/CommandLineTools/SDKs)
    echo "SDKs: $sdks"
    for v in $(echo "$sdks" | sed -n 's/^MacOSX\([0-9][0-9]*\).*\.sdk$/\1/p'); do
        [ "$v" -le "$major" ] || { echo "SDK for macOS $v, newer than $major, found"; return 1; }
    done
    [ "$(xcrun --show-sdk-version | cut -d. -f1)" = "$major" ] || { echo "the default SDK is not macOS $major's"; return 1; }
    xcrun --show-sdk-path
    clang --version
    # Apple clang and its libc++ for C++17 (Qt5 builds) and C++20 (Qt6 builds), for $macos_target
    cat > /tmp/clt-cxx17.cpp <<'EOF'
#include <optional>
#include <string_view>
#include <variant>
#include <filesystem>
#include <shared_mutex>
int main() {
    std::optional<int> o = 1; std::variant<int, double> v = 2.0;
    if constexpr (sizeof(int) == 4) { auto [a, b] = std::pair<int, int>(1, 2); (void)a; (void)b; }
    std::shared_mutex m; std::string_view sv = "x";
    return (*o + (int)std::get<double>(v) + (int)sv.size() + (int)std::filesystem::path("/tmp").empty()) == 4 ? 0 : 1;
}
EOF
    cat > /tmp/clt-cxx20.cpp <<'EOF'
#include <algorithm>
#include <compare>
#include <concepts>
#include <numbers>
#include <ranges>
#include <span>
#include <vector>
#include <bit>
template <std::integral T> constexpr T twice(T x) { return 2 * x; }
struct P { int x, y; auto operator<=>(const P&) const = default; };
consteval int c() { return 3; }
int main() {
    std::vector<int> v{3, 1, 2};
    std::ranges::sort(v);
    std::span<int> s(v);
    auto even = s | std::views::filter([](int i) { return i % 2 == 0; });
    P a{.x = 1, .y = 2}, b{1, 3};
    return (twice(s[0]) == 2 && *even.begin() == 2 && a < b && c() == 3 && std::popcount(7u) == 3 &&
            std::numbers::pi > 3) ? 0 : 1;
}
EOF
    clang++ -std=c++17 -mmacosx-version-min="$macos_target" -O2 /tmp/clt-cxx17.cpp -o /tmp/clt-cxx17 && /tmp/clt-cxx17
    clang++ -std=c++20 -mmacosx-version-min="$macos_target" -O2 /tmp/clt-cxx20.cpp -o /tmp/clt-cxx20 && /tmp/clt-cxx20
    # informational: std::format (libc++ marks it available from macOS 13.3)
    printf '#include <format>\n#include <string>\nint main(){ return std::format("{}", 42) == "42" ? 0 : 1; }\n' > /tmp/clt-format.cpp
    if clang++ -std=c++20 -mmacosx-version-min="$macos_target" /tmp/clt-format.cpp -o /tmp/clt-format && /tmp/clt-format; then
        echo "std::format: OK"
    else
        echo "std::format: not usable"
    fi
    vtool -show-build /tmp/clt-cxx20 | grep -E 'minos|sdk'
}

# Install MacPorts $MACPORTS_VERSION from the official .pkg (also upgrades an older base).
step_macports() {
    if [ -x /opt/local/bin/port ] && [ "$(port version | awk '{print $2}')" = "$MACPORTS_VERSION" ]; then
        port version; return
    fi
    local mac_major name pkg dl sum
    mac_major=$(sw_vers -productVersion | cut -d. -f1)
    case "$mac_major" in
        13) name=Ventura ;; 14) name=Sonoma ;; 15) name=Sequoia ;; 26) name=Tahoe ;; 27) name=GoldenGate ;;
        *) echo "unknown macOS $mac_major: set the MacPorts pkg name"; exit 1 ;;
    esac
    pkg=MacPorts-${MACPORTS_VERSION}-${mac_major}-${name}.pkg
    dl=$(mktemp -d /tmp/macports-dl.XXXX)
    curl -fsSL "${CURL_RETRY[@]}" -o "$dl/$pkg" "https://github.com/macports/macports-base/releases/download/v${MACPORTS_VERSION}/$pkg"
    curl -fsSL "${CURL_RETRY[@]}" -o "$dl/chk.txt" "https://github.com/macports/macports-base/releases/download/v${MACPORTS_VERSION}/MacPorts-${MACPORTS_VERSION}.chk.txt"
    # (chk.txt has whole "SHA2-256(<file>)= <sum>" lines; an empty sum would match a line's prefix)
    sum=$(shasum -a 256 "$dl/$pkg" | cut -d' ' -f1)
    [ -n "$sum" ] && grep -qxF "SHA2-256($pkg)= $sum" "$dl/chk.txt" ||
        { echo "checksum mismatch for $pkg"; exit 1; }
    # Developer ID signature of the MacPorts release manager (notarization can't be checked
    # online from a guest without direct internet access)
    pkgutil --check-signature "$dl/$pkg" > "$dl/sig.txt" || true
    grep -q "signed by a developer certificate issued by Apple for distribution" "$dl/sig.txt" &&
        grep -q "Developer ID Installer: Joshua Root (QTA3A3B7F3)" "$dl/sig.txt" || { cat "$dl/sig.txt"; echo "bad signature"; exit 1; }
    # the .pkg's postinstall runs "port selfupdate", whose rsync can't use the SOCKS proxy and hangs
    # for minutes on a guest without direct internet access: stop it (ports_https_source syncs later)
    if [ -n "$PROXY" ]; then
        ( while sleep 15; do
              pgrep -qx installer || break
              sudo pkill -f 'rsync://rsync\.macports\.org' 2> /dev/null || true
          done ) &
    fi
    sudo installer -pkg "$dl/$pkg" -target /
    wait
    port version
}

# Build every port for $macos_target in macports.conf. On macOS $macos_target itself that is
# MacPorts' default, and its binary archives are built for it; on a newer macOS, ports are built
# from source, since the archives would need that macOS. This applies to the ports installed
# afterwards; step_rebuild_target rebuilds the installed ones that are too new.
# macosx_sdk_version keeps MacPorts' default (this OS's SDK, the CLT's macOS 14 SDK in the tart image).
# Never marked done: a MacPorts upgrade (step_macports) must not lose the settings.
set_macports_conf() { # key value
    local conf=/opt/local/etc/macports/macports.conf
    if grep -q "^$1[[:space:]]" $conf; then
        sudo perl -pi -e "s|^$1\\s.*|$1\\t$2|" $conf
    else
        printf '# Natron (tools/tart/provision.sh)\n%s\t%s\n' "$1" "$2" | sudo tee -a $conf > /dev/null
    fi
}
step_macports_conf() {
    set_macports_conf macosx_deployment_target "$macos_target"
    if [ "$(sw_vers -productVersion | cut -d. -f1)" = "${macos_target%%.*}" ] || [ "$BUNDLE_ONLY_REBUILD" = 1 ]; then
        # BUNDLE_ONLY_REBUILD=1 (newer macOS): the archives are used, and step_rebuild_target
        # rebuilds the ports whose files go into the DMG
        set_macports_conf buildfromsource ifneeded
    else
        # UNTESTED: an SDK image on a macOS newer than $macos_target (BASE_IMAGE). Every port is
        # then built from source (see INSTALL_MACOS.md).
        set_macports_conf buildfromsource always
    fi
    # MacPorts' rev-upgrade never runs by itself, and only reports: step_rebuild_target runs it,
    # rebuilds the broken ports that it may rebuild and fails on the others (broken_ports). By
    # default it runs after every install, upgrade and reclaim, and rebuilds from source the ports
    # whose files link a missing library when their binary archive doesn't fix them: after each
    # port that step_rebuild_target rebuilt, an SDK once rebuilt llvm-19, sqlite3 and kerberos5,
    # and got through about one port per stage, for days.
    set_macports_conf revupgrade_autorun no
    set_macports_conf revupgrade_mode report
    grep -E '^(macosx_deployment_target|macosx_sdk_version|buildfromsource|revupgrade_autorun|revupgrade_mode)[[:space:]]' /opt/local/etc/macports/macports.conf
    grep -q "^macosx_deployment_target[[:space:]]*$macos_target\$" /opt/local/etc/macports/macports.conf
    grep -q '^revupgrade_autorun[[:space:]]*no$' /opt/local/etc/macports/macports.conf
    grep -q '^revupgrade_mode[[:space:]]*report$' /opt/local/etc/macports/macports.conf
}

# Fetch the ports tree over HTTPS (works through the SOCKS proxy; rsync would not).
ports_https_source() {
    local conf=/opt/local/etc/macports/sources.conf
    if grep -q '^rsync://.*\[default\]' $conf; then
        sudo perl -pi -e 's|^rsync://\S+(\s+\[default\])|https://distfiles.macports.org/ports.tar.gz$1|' $conf
    fi
    # transient download/signature failures happen (e.g. HTTP/2 stream errors): retry. After a
    # failed download, the next sync may say "No updates" and leave no ports tree (then portindex
    # can't find the PortGroups): check the tree, and download it again from scratch if needed.
    local i src=/opt/local/var/macports/sources/distfiles.macports.org
    for i in 1 2 3; do
        if $SUDO port -v sync && [ -f "$src/ports/_resources/port1.0/group/github-1.0.tcl" ]; then return 0; fi
        echo "port sync failed, or left no ports tree in $src/ports (attempt $i)"
        sudo rm -rf "$src"
        sleep 20
    done
    return 1
}

# After step_sync (check.sh also compares /opt/MacPorts-Natron with the tree):
# warn (only) if tools/MacPorts/check.sh says the overlay needs an update against this upstream
# ports tree (exit status 1), or couldn't check it (2). $1: appended to the warning.
overlay_check() {
    local rc=0
    (cd "$NATRON/tools/MacPorts" && ./check.sh --all) > "$LOGDIR/check.txt" 2>&1 || rc=$?
    cat "$LOGDIR/check.txt"
    [ "$rc" = 0 ] ||
        echo "WARNING: overlay is out of date with upstream, or could not be checked (check.sh exit status $rc, see $LOGDIR/check.txt)${1:-}"
}

step_overlay() {
    ports_https_source
    sudo mkdir -p /opt/MacPorts-Natron
    sudo chown "$(id -un):staff" /opt/MacPorts-Natron
    grep -q "^file:///opt/MacPorts-Natron" /opt/local/etc/macports/sources.conf ||
        sudo perl -0pi -e 's|^(\S+\s+\[default\])|file:///opt/MacPorts-Natron\n$1|m' /opt/local/etc/macports/sources.conf
    step_sync
    overlay_check
    port file openimageio | grep -q '^/opt/MacPorts-Natron/' || { echo "overlay not used"; exit 1; }
}

# OSMesa and LLVM are static libraries linked into Natron: osmesa-install's release archive for
# $macos_target (osmesa_from_archive), else built for it (osmesa-install.sh honours
# MACOSX_DEPLOYMENT_TARGET). Rebuilt if built for a newer macOS, or if
# they are other versions (e.g. the Mesa 18.3.6 / LLVM 6.0.1 of the images made before 2026-11-27).
# Mesa 25.0.7, the last Mesa with OSMesa, as on Linux (tools/jenkins/include/scripts/pkg/osmesa.sh)
# and Windows (tools/MINGW-packages/mingw-w64-osmesa); see INSTALL_MACOS.md, install section 4.
osmesa_version=25.0.7
osmesa_llvm_version=19.1.7
# The osmesa-install commit that built them is in OSMESA_STAMP (#2050): a new pin with the same
# Mesa and LLVM versions (a new patch) rebuilds them too. The commit is the one of the
# osmesa-install checkout (in CI, NATRON_OSMESA_INSTALL_COMMIT of tools/jenkins/macos-release.sh),
# or, for the copy that tart-common.sh syncs into a VM (no .git), its .osmesa-install-commit; with
# neither, it is not checked.
OSMESA_STAMP=/opt/osmesa/osmesa-install-commit
osmesa_commit() {
    git -C "$OSMESA_SRC" rev-parse HEAD 2> /dev/null || cat "$OSMESA_SRC/.osmesa-install-commit" 2> /dev/null || true
}
osmesa_ok() {
    local commit
    commit=$(osmesa_commit)
    [ -f /opt/osmesa/lib/libMangledOSMesa32.a ] && [ -x /opt/llvm/bin/llvm-config ] &&
        grep -qx "Version: $osmesa_version" /opt/osmesa/lib/pkgconfig/osmesa.pc &&
        [ "$(/opt/llvm/bin/llvm-config --version)" = "$osmesa_llvm_version" ] &&
        { [ -z "$commit" ] || [ "$(cat "$OSMESA_STAMP" 2> /dev/null)" = "$commit" ]; } &&
        "$CHECK_MINOS" -N -t "$macos_target" /opt/osmesa/lib /opt/llvm/lib/libLLVMSupport.a > /dev/null
}
# osmesa-install's release archive of the pinned commit (NATRON_OSMESA_INSTALL_TAG and its SHA-256,
# tools/jenkins/macos-release.sh), built for $macos_target: osmesa/ and llvm/ side by side, as
# /opt/osmesa and /opt/llvm (osmesa.pc and OSMesaConfig.cmake are relocatable and find LLVM in
# ../llvm), with link-flags.txt in /opt/osmesa (tools/jenkins/build-plugins.sh), as the Windows
# osmesa package installs it. Only when the osmesa-install checkout is that commit (a tart VM uses
# the host's checkout); otherwise, or if the download or a check fails, step_osmesa builds them.
osmesa_from_archive() {
    local commit sum name d url
    [ -n "${NATRON_OSMESA_INSTALL_TAG:-}" ] || return 1
    commit=$(osmesa_commit)
    if [ -n "$commit" ] && [ "$commit" != "$NATRON_OSMESA_INSTALL_COMMIT" ]; then
        echo "osmesa-install $commit is not the commit of $NATRON_OSMESA_INSTALL_TAG ($NATRON_OSMESA_INSTALL_COMMIT): building OSMesa and LLVM"
        return 1
    fi
    case $(uname -m) in
        arm64) sum=$NATRON_OSMESA_ARCHIVE_SHA256_ARM64 ;;
        x86_64) sum=$NATRON_OSMESA_ARCHIVE_SHA256_X86_64 ;;
        *) return 1 ;;
    esac
    name=osmesa-install-$NATRON_OSMESA_INSTALL_TAG-macos${macos_target%%.*}-$(uname -m)
    url=https://github.com/devernay/osmesa-install/releases/download/$NATRON_OSMESA_INSTALL_TAG/$name.tar.xz
    d=$(mktemp -d /tmp/osmesa-archive.XXXX)
    if ! curl -fsSL "${CURL_RETRY[@]}" -o "$d/$name.tar.xz" "$url"; then
        echo "cannot download $url: building OSMesa and LLVM"; rm -rf "$d"; return 1
    fi
    if [ "$(shasum -a 256 "$d/$name.tar.xz" | cut -d' ' -f1)" != "$sum" ]; then
        echo "$name.tar.xz: SHA-256 is not $sum: building OSMesa and LLVM"; rm -rf "$d"; return 1
    fi
    tar -C "$d" -xJf "$d/$name.tar.xz"
    sudo rm -rf /opt/osmesa /opt/llvm
    sudo mkdir -p /opt/osmesa /opt/llvm
    sudo chown "$(id -un):staff" /opt/osmesa /opt/llvm
    cp -R "$d/$name/osmesa/." /opt/osmesa/
    cp -R "$d/$name/llvm/." /opt/llvm/
    cp "$d/$name/link-flags.txt" "$d/$name/README.txt" /opt/osmesa/
    cp -R "$d/$name/licenses" /opt/osmesa/
    echo "$NATRON_OSMESA_INSTALL_COMMIT" > "$OSMESA_STAMP"
    rm -rf "$d"
    if osmesa_ok; then
        echo "OSMesa $osmesa_version and LLVM $osmesa_llvm_version from $name.tar.xz"
    else
        echo "$name.tar.xz: not Mesa $osmesa_version / LLVM $osmesa_llvm_version for macOS $macos_target: building OSMesa and LLVM"
        return 1
    fi
}
step_osmesa() {
    if osmesa_ok; then return; fi
    if [ -d /opt/osmesa/lib ] || [ -d /opt/llvm/lib ]; then
        echo "OSMesa/LLVM missing, not Mesa $osmesa_version / LLVM $osmesa_llvm_version, not built by osmesa-install $(osmesa_commit), or built for a macOS newer than $macos_target: installing them again"
    fi
    if osmesa_from_archive; then return; fi
    sudo rm -rf /opt/osmesa /opt/llvm
    sudo mkdir -p /opt/osmesa /opt/llvm
    sudo chown "$(id -un):staff" /opt/osmesa /opt/llvm
    $PORT install cmake autoconf automake libtool pkgconfig xz meson ninja python$pyv py$pyv-mako py$pyv-yaml py$pyv-packaging
    mkdir -p "$OSMESA_SRC/build"
    (cd "$OSMESA_SRC/build" && env OSMESA_VERSION="$osmesa_version" LLVM_VERSION="$osmesa_llvm_version" LLVM_BUILD=1 \
        PYTHON="/opt/local/bin/python$pyver" MKJOBS="$JOBS" MACOSX_DEPLOYMENT_TARGET="$macos_target" ../osmesa-install.sh)
    osmesa_commit > "$OSMESA_STAMP"
    osmesa_ok
}

# Natron and the plug-ins are built with Apple clang, the plug-ins with MacPorts' libomp
# (compiler-common.sh); the MacPorts clang is the fallback when Apple clang can't build
# with libomp, or with NATRON_MACOS_CLANG=macports.
step_compiler() {
    $PORT install libomp
    sudo port setrequested libomp
    local probe=$NATRON/tools/jenkins/omp-probe.cpp
    /usr/bin/clang++ -std=c++17 -DREQUIRED_CPLUSPLUS=201703L -Xpreprocessor -fopenmp -I/opt/local/include/libomp "$probe" -o /tmp/t -L/opt/local/lib/libomp -lomp
    /tmp/t
    otool -L /tmp/t
    sudo port select clang none || true
    $PORT install clang-${clang_version}
    sudo port setrequested clang-${clang_version}
    clang++-mp-${clang_version} -stdlib=libc++ -std=c++17 -DREQUIRED_CPLUSPLUS=201703L -fopenmp "$probe" -o /tmp/t
    /tmp/t
    otool -L /tmp/t
}

# (no wget: the macOS scripts download with curl, and wget's gnutls and libproxy pulled in
# cairo +x11 and X11 libraries)
step_tools() {
    $PORT install gsed gawk coreutils findutils gzip bash bison flex doxygen \
        texinfo meson ninja help2man unzip
    # Google Test for the Tests binary (Tests/CMakeLists.txt; a static library, not in the DMG)
    $PORT install gtest
}

# pango without X11, like cairo and glib2 (its default +x11, which librsvg's binary archive brings
# in, needs cairo +x11 to be built from source, and bundles libX11, libXft... in the DMG)
pango_no_x11() {
    if port -q installed pango 2> /dev/null | grep '(active)' | grep -q '+x11'; then
        $PORT -n upgrade --enforce-variants pango -x11
    elif ! port -q installed pango 2> /dev/null | grep -q '(active)'; then
        $PORT install pango -x11
    fi
}

step_libs() {
    $PORT install dbus
    $PORT install glib2 -x11
    # Boost: boost191 alone (CY2027's 1.91, as the Linux SDK's), in /opt/local/libexec/boost/1.91,
    # where common.sh's BOOST_ROOT points; not the "boost" meta-port (boost176, MacPorts' default
    # version). The ports that only build against Boost's headers (librevenge, libcdr-0.1) pull in
    # boost176 to build: prune_boosts removes it afterwards (step_fixups).
    $PORT install libjpeg-turbo libpng tiff expat boost191
    $PORT install cairo -x11
    $PORT install x264 x265
    $PORT install libvpx +highbitdepth
    $PORT install libraw +gpl2 +gpl3
    $PORT uninstall ilmbase opencv4 field3d || true
    $PORT install -f openexr
    $PORT install minizip-ng pystring
    [ -e /opt/local/include/minizip-ng ] || sudo ln -s . /opt/local/include/minizip-ng
    $PORT install opencolorio  -quartz $nopy
    $PORT install seexpr211
    pango_no_x11
    # vala (to build librsvg) without its default +valadoc, which pulls in graphviz with gd2 and
    # X11 libraries, built from source
    $PORT install vala -valadoc
    $PORT install librsvg -quartz
    # poppler -boost: its Splash backend works without Boost, which would pull in boost188
    $PORT install poppler -boost librevenge libcdr-0.1 sox libzip
    sudo sed -i '' -e 's/Zstd::Zstd/zstd/' /opt/local/lib/pkgconfig/libzip.pc
    $PORT install ImageMagick7 +natron -x11 -openexr
    $PORT install ffmpeg +gpl2 +highbitdepth +natronmini
    # COMMERCIAL builds (NATRON_LICENSE=COMMERCIAL): LGPL FFmpeg, LibRaw and libheif in libexec
    $PORT install ffmpeg-lgpl libraw-lgpl libheif-lgpl
    # openimageio without Python bindings (oiio_python_variants): nothing uses them, and they
    # pulled NumPy in
    $PORT install openimageio +freetype +natron +opencolorio +openjpeg $(oiio_python_variants)
}

# pip can't use a SOCKS proxy (vendored urllib3 bug), so fetch the wheel with curl,
# check it against the expected sha256, and install it offline.
pip_install_wheel() { # project version sha256
    local url file sha d
    d=$(mktemp -d /tmp/wheel.XXXX)
    curl -fsSL "${CURL_RETRY[@]}" -o "$d/release.json" "https://pypi.org/pypi/$1/$2/json"
    read -r url sha < <(python$pyver -c 'import json,sys
u=[u for u in json.load(sys.stdin)["urls"] if u["packagetype"]=="bdist_wheel"][0]
print(u["url"], u["digests"]["sha256"])' < "$d/release.json")
    file=$d/$(basename "$url")
    curl -fsSL "${CURL_RETRY[@]}" -o "$file" "$url"
    [ "$sha" = "$3" ] || { echo "PyPI lists sha256 $sha for $1 $2, expected $3"; return 1; }
    [ "$(shasum -a 256 "$file" | cut -d" " -f1)" = "$3" ] || { echo "sha256 mismatch for $file"; return 1; }
    sudo pip-$pyver install --no-index --no-deps "$file"
    python$pyver -c "import importlib.metadata as m; assert m.version('$1') == '$2'"
}

step_python_qt() {
    $PORT install py$pyv-pip
    $PORT install py$pyv-sphinx
    # Only the Qt ports that py$pyv-$pyside depends on: they have every module that Natron
    # builds with and that the packages ship (tools/jenkins/qt-modules.sh), and macdeployqt
    # (qttools). Not the qt5 meta-port, whose other modules (qttranslations, qtimageformats,
    # qtquickcontrols, qtconnectivity, ...) nothing uses.
    $PORT install py$pyv-$pyside
    sudo port select --set python python$pyv
    sudo port select --set python3 python$pyv
    sudo port select --set sphinx py$pyv-sphinx
    # shellcheck disable=SC2086 # the version and the sha256
    pip_install_wheel QtPy $qtpy
    local py=/opt/local/Library/Frameworks/Python.framework/Versions/$pyver
    if [ "$SDK_FLAVOUR" = qt5 ]; then sudo ln -sf shiboken2-$pyver /opt/local/bin/shiboken2; fi
    [ -e /opt/local/Library/lib ] || sudo ln -s Frameworks /opt/local/Library/lib
    # the generator that Natron's CMake build uses (qt5: cmake/PySide2FromPython.cmake; qt6: the
    # Shiboken6Tools CMake package of py313-pyside6 +extracmakepcfiles, in /opt/local/lib/cmake)
    [ -x $py/lib/python$pyver/site-packages/${shiboken}_generator/$shiboken ]
    if [ "$SDK_FLAVOUR" = qt6 ]; then
        for f in PySide6/PySide6Config.cmake Shiboken6/Shiboken6Config.cmake Shiboken6Tools/Shiboken6ToolsConfig.cmake; do
            [ -f "/opt/local/lib/cmake/$f" ] || { echo "Error: no /opt/local/lib/cmake/$f (py$pyv-pyside6 +extracmakepcfiles)"; return 1; }
        done
    fi
    # the PySide modules that Natron loads (typesystem_*.xml, AppManager.cpp's qtpy imports)
    python$pyver -c "import $pysidemod.QtCore, $pysidemod.QtGui, $pysidemod.QtWidgets, $pysidemod.QtUiTools, qtpy.QtCore, qtpy.QtGui; print('$pysidemod', $pysidemod.__version__, 'Qt', $pysidemod.QtCore.qVersion())"
}

# The Boosts other than boost191 (step_libs): the "boost" meta-port (boost176) of the SDKs made
# before, poppler +boost's boost188, and the boost176 that MacPorts installs to build the ports
# that use the boost PortGroup's default version as a build dependency (librevenge, libcdr-0.1),
# when nothing links them (no_unwanted_ports fails if one stays).
prune_boosts() {
    local ports
    ports=$(port -q installed 2>/dev/null | awk '$1 ~ /^boost[0-9]*$/ && $1 != "boost191" {print $1}' | sort -u) || return 1
    [ -n "$ports" ] || return 0
    # shellcheck disable=SC2086 # one word per port
    if group_unused $ports; then
        echo "===== uninstalling the Boosts other than boost191 (unused): $(tr '\n' ' ' <<< "$ports")"
        # shellcheck disable=SC2086
        uninstall_all $ports
    fi
}

# Idempotent fixes of installed files that a port upgrade may undo, and the port selections
# (images made before 2026-11-27: step_osmesa selected python27). Never marked done: re-run on every create/update.
step_fixups() {
    system_proxy off   # only step_clt turns it on, for softwareupdate
    [ -e /opt/local/include/minizip-ng ] || sudo ln -s . /opt/local/include/minizip-ng
    sudo sed -i '' -e 's/Zstd::Zstd/zstd/' /opt/local/lib/pkgconfig/libzip.pc
    sudo port select --set python python$pyv
    sudo port select --set python3 python$pyv
    sudo port select --set sphinx py$pyv-sphinx
    if [ "$SDK_FLAVOUR" = qt5 ]; then sudo ln -sf shiboken2-$pyver /opt/local/bin/shiboken2; fi
    [ -e /opt/local/Library/lib ] || sudo ln -s Frameworks /opt/local/Library/lib
    if [ -x /opt/local/bin/dmgbuild-$pyver ]; then sudo ln -sf dmgbuild-$pyver /opt/local/bin/dmgbuild; fi
    prune_boosts
    no_unwanted_ports
    registry_platform_check
}

# With MP_PLATFORM, every installed port is registered for it (darwin 23): a port registered for
# another platform was installed by a command that bypassed $PORT, from the runner's archives or
# built from source for it, and the next update would rebuild it ("platform mismatch").
registry_platform_check() {
    [ ${#MP_PLATFORM[@]} -gt 0 ] || return 0
    local want="darwin ${MP_PLATFORM[0]#os.major=}" other
    # (a port that works on any macOS registers "darwin any")
    other=$(port -v -q installed 2>/dev/null |
        awk -v w="platform='$want'" '/platform=/ && index($0, w) == 0 && !/platform=.[a-z]+ any./ {print $1}' | sort -u)
    if [ -n "$other" ]; then
        echo "Error: ports registered for another platform than $want (installed without MP_PLATFORM: use \$PORT): $(tr '\n' ' ' <<< "$other")"
        return 1
    fi
    echo "all installed ports are registered for $want"
}

# The GCC ports (compilers, their libc++ and runtimes), as an awk regular expression.
gcc_ports_re='gcc[0-9]+(-libcxx)?|libgcc[0-9]*'

# Ports that the SDK must not have: GCC (its runtime came only with the +gfortran variants of NumPy
# and FFTW), NumPy (the overlay's py$pyv-$pyside and openimageio without python variants don't
# need it), QtWebEngine (qt5-qtwebengine, qt6-qtwebengine) with pulseaudio and FFTW (the overlay's
# py$pyv-$pyside doesn't need it), qt5-qtsvg and qt5-qtimageformats (Natron uses neither, and the
# overlay's py$pyv-pyside2, qt3d and qtdeclarative don't depend on them), the Boosts other than
# boost191 (prune_boosts), poppler's PDF-signature backends with their chains (the overlay's
# poppler has neither GPGME nor NSS: prune_signature_ports), giflib5 (the overlay's libjxl
# uses giflib6: one libgif.7.dylib in the SDK), and zstdConfig.cmake (the qt6 ports can't be built
# while it is active, and the overlay's minizip-ng doesn't need it). Fail if one is installed, so that a new dependency
# on it, or a skipped cleanup in step_update, shows.
no_unwanted_ports() {
    local ports
    ports=$(port -q installed 2>/dev/null | awk -v re="^($gcc_ports_re|py[0-9]+-numpy|qt5-qtwebengine|qt6[0-9]*-qtwebengine|qt5-qtsvg|qt5-qtimageformats|pulseaudio|fftw-3|fftw-3-single|boost[0-9]*|gpgmepp|gpgme|libassuan|libgpg-error|gnupg2|nss|nspr|giflib5|zstdConfig\.cmake)\$" '$1 ~ re && $1 != "boost191" {print $1}' | sort -u) || return 1
    if [ -n "$ports" ]; then
        ports=$(tr '\n' ' ' <<< "$ports")
        echo "Error: ports that the SDK must not have are installed: ${ports% } (port -q dependents ${ports% } shows what needs them)"
        return 1
    fi
}

step_dmgtools() {
    $PORT install py$pyv-dmgbuild
    # the port only installs dmgbuild-$pyver (no port select group)
    [ -e /opt/local/bin/dmgbuild ] || sudo ln -s dmgbuild-$pyver /opt/local/bin/dmgbuild
    command -v dmgbuild || { echo "dmgbuild not in PATH"; ls /opt/local/bin | grep -i dmgbuild || true; exit 1; }
    dmgbuild --help > /dev/null
    command -v oiiotool && command -v sips
}


# Re-publish the overlay (used by builds, in case tools/MacPorts changed since the image was made).
# This makes Portfile changes visible to MacPorts; installed ports are only rebuilt by "update".
step_sync() {
    (cd "$NATRON/tools/MacPorts" && ./sync.sh) > "$LOGDIR/sync-portindex.txt" 2>&1
    tail -5 "$LOGDIR/sync-portindex.txt"
    grep -q "Ports failed:[[:space:]]*0" "$LOGDIR/sync-portindex.txt" || { echo "portindex failed on the overlay"; return 1; }
    # an empty or partial overlay also gives "Ports failed: 0": check that MacPorts really uses it
    port file openimageio | grep -q '^/opt/MacPorts-Natron/' || { echo "overlay not used (port file openimageio)"; return 1; }
}

# Ports pinned in the overlay: the port directories with a PINNED file
# (tools/MacPorts/README.txt), pinned either ahead of upstream (a newer version)
# or held at an older one. MacPorts never downgrades, and an "ahead" port may
# have been installed from upstream before, so reinstall a pinned port whenever
# its installed version differs from the overlay's.
pinned_ports() {
    local f d n
    for f in "$NATRON"/tools/MacPorts/*/*/PINNED; do
        [ -f "$f" ] || continue
        d=$(dirname "$f")
        n=$(awk '$1 == "name" {print $2; exit}' "$d/Portfile" 2>/dev/null)
        case "$n" in ''|*'$'*|*'['*) n=$(basename "$d") ;; esac
        echo "$n"
    done
}
step_pins() {
    local p v want have variants vfile
    for p in $(pinned_ports); do
        vfile=$LOGDIR/pins-$p.variants
        have=$(port -q installed "$p" 2>/dev/null | awk '/\(active\)/{print $2}')
        if [ -z "$have" ]; then
            # an interrupted reinstall: install it again with the saved variants
            if [ -f "$vfile" ]; then
                variants=$(cat "$vfile")
                echo "$p: not installed, reinstalling with$variants"
                $PORT install "$p" $variants
            fi
            continue
        fi
        want=$(port -q info --version "$p")
        case "$have" in
            "@$want"_*) echo "$p: $have matches the overlay ($want)" ;;
            *)
                variants=$(echo "$have" | sed -e 's/^@[^+]*//' -e 's/+/ +/g')
                echo "$variants" > "$vfile"
                echo "$p: installed $have, overlay has $want: reinstalling with$variants"
                # one version at a time: with several installed, "port uninstall $p" refuses to choose
                for v in $(port -q installed "$p" | awk '{print $2}'); do
                    $SUDO port -v -N -f uninstall "$p" "$v"
                done
                $PORT install "$p" $variants
                ;;
        esac
        rm -f "$vfile"
    done
}

# An SDK provisioned with an older Python (qt5: 3.10 until 2026-11-17): install the py$pyv ports
# and build openimageio without its python variant (an SDK made before oiio_python_variants
# dropped it). Each check looks at the result of the step, not at
# a marker, so that an interrupted migration is completed by the next update (python_qt and
# dmgtools are idempotent). The fixups step, run after update, then selects python$pyv and
# re-creates the links. The old pyNNN ports are left installed (see INSTALL_MACOS.md to remove them).
step_python_migrate() {
    local site=/opt/local/Library/Frameworks/Python.framework/Versions/$pyver/lib/python$pyver/site-packages
    if ! port -q installed py$pyv-$pyside 2>/dev/null | grep -q '(active)' ||
        ! [ -x $site/${shiboken}_generator/$shiboken ] ||
        ! python$pyver -c "import qtpy, $pysidemod.QtCore" 2>/dev/null; then
        echo "===== installing the Python $pyver ports"
        step_python_qt
    fi
    if ! [ -x /opt/local/bin/dmgbuild-$pyver ]; then
        echo "===== installing dmgbuild for Python $pyver"
        step_dmgtools
    fi
    if awk '/\(active\)/ && /\+python[0-9]+/ {ok = 1} END {exit !ok}' <<< "$(port -q installed openimageio 2>/dev/null)"; then
        echo "===== switching openimageio to no python variant"
        $PORT -n upgrade --enforce-variants openimageio +freetype +natron +opencolorio +openjpeg $(oiio_python_variants)
    fi
}

# The ports whose files go into the DMG (tools/jenkins/build-OSX-installer.sh): the ports that
# step_libs and step_python_qt install, libomp, every Qt subport (qt5- or qt6-), and the ports owning the
# libraries that their Mach-O files link (otool -L), recursively. When this list misses a port,
# the minos check of the DMG fails and lists its files: add the port to bundle_roots. (Every Qt
# subport counts, also those whose modules or plug-ins the DMG leaves out, tools/jenkins/qt-modules.sh:
# qt5's qtdeclarative, or qt6's qtdeclarative, qtsvg, qtimageformats, qtshadertools and
# qtlanguageserver, which qttools pulls in. They are rebuilt for the target without need, but the
# list can't miss a Qt library that the DMG ships.)
bundle_roots() {
    echo dbus glib2 libjpeg-turbo libpng tiff expat boost191 cairo x264 x265 libvpx libraw \
        openexr minizip-ng pystring opencolorio seexpr211 librsvg poppler librevenge \
        libcdr-0.1 sox libzip ImageMagick7 ffmpeg openimageio python$pyv py$pyv-$pyside libomp
    port -q installed active | awk -v p="$qtports" 'index($1, p) == 1 {print $1}'
}
macho_files() { # NUL-separated paths on stdin: print the Mach-O files
    LC_ALL=C xargs -0 file -N -F $'\t' | LC_ALL=C awk -F '\t' '$2 ~ /Mach-O/ && $1 !~ / \(for architecture [^)]*\):?$/ {print $1}'
}
bundled_ports() {
    { set +x; } 2> /dev/null   # one trace line per file (100k) otherwise; this runs in a subshell
    local p roots seen todo deps others linked
    roots=$(for p in $(bundle_roots); do port -q installed "$p" 2> /dev/null | grep -q '(active)' && echo "$p"; done | sort -u)
    # shellcheck disable=SC2086
    # symlinks are resolved: e.g. python311's bin/python3.11 points into its Python.framework
    seen=$(port -q contents $roots | sed 's/^[[:space:]]*//' | while IFS= read -r f; do
               [ ! -L "$f" ] || f=$(realpath "$f" 2> /dev/null) || continue
               [ -f "$f" ] && printf '%s\0' "$f"
           done | macho_files | sort -u)
    todo=$seen
    while [ -n "$todo" ]; do
        linked=$(echo "$todo" | while IFS= read -r f; do otool -L "$f" 2> /dev/null | awk 'NR > 1 && $1 ~ "^/opt/local/" {print $1}'; done | sort -u)
        deps=$(echo "$linked" | while IFS= read -r f; do [ -z "$f" ] || realpath "$f" 2> /dev/null || true; done | sort -u)
        todo=$(comm -13 <(echo "$seen") <(echo "$deps"))
        seen=$(printf '%s\n%s\n' "$seen" "$todo" | sed '/^$/d' | sort -u)
    done
    # the files outside the root ports: their owners
    # shellcheck disable=SC2086
    others=$(comm -13 <(port -q contents $roots | sed 's/^[[:space:]]*//' | sort -u) <(echo "$seen"))
    {
        echo "$roots"
        [ -z "$others" ] || echo "$others" | tr '\n' '\0' | xargs -0 port provides | sed -n 's/.* is provided by: //p'
    } | sed '/^$/d' | sort -u
}

# The active ports that have a Mach-O file built for a macOS newer than $macos_target: installed
# from MacPorts' binary archives, or built before step_macports_conf set the deployment target.
# With BUNDLE_ONLY_REBUILD=1, only the ports whose files go into the DMG (bundled_ports).
# The ports it looks at (those that step_rebuild_target may rebuild) go to REBUILD_CANDIDATES.
REBUILD_CANDIDATES=$LOGDIR/rebuild_target.candidates
ports_newer_than_target() {
    local p rc candidates
    if [ "$BUNDLE_ONLY_REBUILD" = 1 ]; then
        candidates=$(bundled_ports)
        echo "$(echo "$candidates" | wc -l | tr -d ' ') ports go into the DMG: $(echo "$candidates" | tr '\n' ' ')" >&2
    else
        candidates=$(port -q installed active | awk '{print $1}')
    fi
    echo "$candidates" | sed '/^$/d' | LC_ALL=C sort -u > "$REBUILD_CANDIDATES"
    for p in $candidates; do
        rc=0
        # -N: ports may install files without a minimum version (e.g. archives of non-Mach-O
        # objects); the DMG check (natron-build.sh, launchBuildMain.sh) is strict
        port -q contents "$p" | "$CHECK_MINOS" -N -t "$macos_target" -l > /dev/null 2>&1 || rc=$?
        case $rc in
            0) ;;
            1) echo "$p" ;;
            *) echo "WARNING: check-minos.sh failed (status $rc, otool could not read a file) on the files of $p" >&2 ;;
        esac
    done
}

# Print the given ports in dependency order (dependencies first; tsort(1) breaks cycles).
deps_order() {
    local set=" $* " p rest d
    {
        for p in "$@"; do echo "$p $p"; done
        port -q info --line --name --depends_fetch --depends_extract --depends_patch \
            --depends_build --depends_lib --depends_run "$@" |
            while IFS=$'\t' read -r p rest; do
                for d in $(echo "$rest" | tr ',' ' '); do
                    case "$set" in *" $d "*) [ "$d" = "$p" ] || echo "$d $p" ;; esac
                done
            done
    } | tsort 2>/dev/null
}

# The ports whose Mach-O files link a library that is missing (e.g. a dependency that changed
# its install name without a revision bump of its dependents), or the wrong C++ library: those
# of "port rev-upgrade", which only reports them (revupgrade_mode report, step_macports_conf).
# Prints their names; its report (with the broken files) goes to stderr.
broken_ports() {
    { set +x; } 2> /dev/null   # the report is printed once, below
    local conf=/opt/local/etc/macports/macports.conf out
    # in rebuild mode, rev-upgrade would rebuild them, from source the second time
    grep -q '^revupgrade_mode[[:space:]]*report$' $conf || { echo "broken_ports: revupgrade_mode is not report in $conf" >&2; return 1; }
    # (-v: the report names the missing libraries)
    out=$($SUDO port -v -N rev-upgrade 2>&1) || { printf '%s\n' "$out" >&2; echo "broken_ports: port rev-upgrade failed" >&2; return 1; }
    printf '%s\n' "$out" >&2
    printf '%s\n' "$out" | revupgrade_report_ports
}
# The port names in the report of "port rev-upgrade" (revupgrade_mode report) on stdin: after
# "--->  Found N broken ports:", one line per port, "     NAME @VERSION_REVISION+VARIANTS",
# followed by its broken files, indented further.
revupgrade_report_ports() {
    awk '/^---> +Found [0-9]+ broken ports?:/ {f = 1; next} f && /^     [^ ]/ {print $1}' | LC_ALL=C sort -u
}
# The error message of the broken ports, which BROKEN_PORTS_FILE lists (for macos_sdk.yml's annotation).
BROKEN_PORTS_FILE=$LOGDIR/broken-ports.txt
broken_ports_error() { # port...
    printf '%s\n' "$@" > "$BROKEN_PORTS_FILE"
    echo "ERROR: ports with broken links (port rev-upgrade, above): $*"
    echo "MacPorts' rev-upgrade would rebuild them from source (it only reports here, see step_macports_conf)."
    echo "After an update of the SDK, rebuild it from scratch. If a rebuild from scratch has them too, fix the cause: the ports tree, the overlay, or a port that the SDK no longer needs."
}

# Rebuild from source, for $macos_target, every installed port built for a newer macOS, in
# dependency order (so that static libraries and headers come from rebuilt dependencies).
# Resumable: a port is selected by its files, so the ports already rebuilt are skipped.
# A port still too new after its rebuild (prebuilt binaries, or a build system ignoring
# MACOSX_DEPLOYMENT_TARGET) is listed in rebuild_target.skip with its version, and only rebuilt
# again when its version changes; the minos check of the DMG (check-minos.sh, natron-build.sh)
# tells whether that matters. E.g. librsvg-2.a (not in the DMG) has the objects of the Rust
# standard library of MacPorts' rust archive, built for the macOS of its builder; librsvg's
# dylib has minos $macos_target but links the same objects (ld warns).
# The links are checked before (broken_ports): every broken port is rebuilt from source, once,
# with the others: those that it may rebuild (ports_newer_than_target) and the others (a build
# tool that isn't in the DMG, with BUNDLE_ONLY_REBUILD=1, e.g. one that step_update left at its
# installed version and whose dependency changed). They are checked again after the rebuilds,
# where any broken port fails it.
# Never marked done: run after every update.
step_rebuild_target() {
    local skip=$LOGDIR/rebuild_target.skip p v bdeps variants vfile out todo=() failed=() n=0
    rm -f "$BROKEN_PORTS_FILE"
    touch "$skip"
    pango_no_x11   # SDKs made before step_libs had it
    # a rebuild below interrupted between the uninstall and the install: install the port again
    for vfile in "$LOGDIR"/rebuild-*.variants; do
        [ -f "$vfile" ] || continue
        p=$(basename "$vfile" .variants); p=${p#rebuild-}
        if ! port -q installed "$p" 2> /dev/null | grep -q '(active)'; then
            echo "===== $p: not installed (interrupted rebuild), installing it with$(cat "$vfile")"
            # shellcheck disable=SC2046
            $PORT install "$p" $(cat "$vfile")
        fi
        rm -f "$vfile"
    done
    local newer
    newer=$(ports_newer_than_target)   # not in the for: a failure must stop the step
    for p in $newer; do
        v=$(port -q installed "$p" | awk '/\(active\)/ {print $2}')
        if grep -qxF "$p $v" "$skip"; then
            echo "$p $v: still built for a macOS newer than $macos_target after a rebuild, skipped"
            continue
        fi
        todo+=("$p")
    done
    local broken others
    broken=$(broken_ports)
    others=$(LC_ALL=C comm -23 <(echo "$broken" | sed '/^$/d') "$REBUILD_CANDIDATES")
    # the broken ones that are not too new (or were skipped), build tools included: rebuilt too,
    # from source, once
    for p in $broken; do
        case " ${todo[*]:-} " in *" $p "*) ;; *) todo+=("$p") ;; esac
    done
    [ -z "$broken" ] || echo "===== broken ports, rebuilt below: $(echo "$broken" | tr '\n' ' ')"
    [ -z "$others" ] || echo "===== broken build tools, rebuilt once from source: $(echo "$others" | tr '\n' ' ')"
    [ ${#todo[@]} -gt 0 ] || { echo "all installed ports are built for macOS $macos_target or older"; return 0; }
    echo "===== ${#todo[@]} ports to rebuild (built for a macOS newer than $macos_target, or broken): ${todo[*]}"
    for p in $(deps_order "${todo[@]}"); do
        n=$((n + 1))
        echo "===== [$n/${#todo[@]}] rebuilding $p for macOS $macos_target $(date '+%F %T')"
        # BUNDLE_ONLY_REBUILD: its build dependencies first, without -s, from the binary archives
        # (with -s, the missing ones would be built from source)
        if [ "$BUNDLE_ONLY_REBUILD" = 1 ]; then
            bdeps=$(port -q info --line --depends_fetch --depends_extract --depends_patch --depends_build "$p" | tr '\t,' '  ')
            # shellcheck disable=SC2086
            [ -z "${bdeps// /}" ] || $PORT install $bdeps || true   # a failure shows up in the rebuild below
        fi
        out=/tmp/rebuild-$p.out   # not in $LOGDIR: the step log has it already
        if ! $PORT -n -s upgrade --force "$p" 2>&1 | tee "$out"; then
            # A port that can't be built while it is active (flite links the installed
            # libflite.dylib: "can't link a dylib with itself"): uninstall, build, or put the
            # binary archive back if the build fails. Any other failure: keep the installed port.
            if ! grep -q "can't link a dylib with itself" "$out"; then
                rm -f "$out"
                echo "ERROR: could not rebuild $p"
                failed+=("$p")
                continue
            fi
            # its variants: the positive ones, and the requested ones, with the negative ones
            # (e.g. -x11), which "port -q installed" doesn't show
            v=$(port -q installed "$p" | awk '/\(active\)/ {print $2}')
            variants="$(echo "$v" | sed -e 's/^@[^+]*//' -e 's/+/ +/g') $(port -v installed "$p" |
                sed -n "/(active)/s/.*requested_variants='\([^']*\)'.*/\1/p" | sed 's/\([+-]\)/ \1/g')"
            echo "===== rebuilding $p $v again, uninstalled first, with$variants"
            echo "$variants" > "$LOGDIR/rebuild-$p.variants"
            # shellcheck disable=SC2086
            if ! { $SUDO port -v -N -f uninstall "$p" "$v" && $PORT -n -s install "$p" $variants; }; then
                # shellcheck disable=SC2086
                port -q installed "$p" 2> /dev/null | grep -q '(active)' || $PORT install "$p" $variants || true
                # go on with the other ports, fail at the end
                rm -f "$LOGDIR/rebuild-$p.variants" "$out"
                echo "ERROR: could not rebuild $p"
                failed+=("$p")
                continue
            fi
            rm -f "$LOGDIR/rebuild-$p.variants"
        fi
        rm -f "$out"
        # a build tool (not a candidate) may stay built for a newer macOS: it isn't in the DMG
        if ! grep -qxF "$p" "$REBUILD_CANDIDATES"; then :
        elif port -q contents "$p" | "$CHECK_MINOS" -N -t "$macos_target" -l; then :; else
            v=$(port -q installed "$p" | awk '/\(active\)/ {print $2}')
            echo "WARNING: $p $v is still built for a macOS newer than $macos_target"
            echo "$p $v" >> "$skip"
        fi
    done
    echo "===== ports still built for a macOS newer than $macos_target (see $skip):"
    cat "$skip"
    if [ ${#failed[@]} -gt 0 ]; then echo "===== ports that could not be rebuilt: ${failed[*]}"; return 1; fi
    broken=$(broken_ports)
    # shellcheck disable=SC2086 # one word per port
    [ -z "$broken" ] || { echo "===== ports still broken after the rebuilds"; broken_ports_error $broken; return 1; }
}

# True if none of the installed ports given (a group, e.g. a library and its runtime) is used by a
# port outside the group: none of the Mach-O files of their other registered dependents links one
# of their files (otool -L; an @rpath, @loader_path or @executable_path entry by its file name).
# The registry is not enough: it keeps the dependencies a port had when it was built, e.g. onetbb
# for an openimageio built when it depended on it, and later built without. A failed query means
# "used" (false). A use that is not a link (a run dependency, dlopen) is not seen: the dependents
# are logged, and step_rebuild_target (rev-upgrade) catches a library removed from under a link.
group_unused() { # port...
    local p group="" files deps linked hits=""
    for p in "$@"; do
        if [ -n "$(port -q installed "$p" 2>/dev/null)" ]; then group="$group $p"; fi
    done
    [ -n "$group" ] || return 1
    # shellcheck disable=SC2086 # one word per port
    files=$(port -q contents $group | sed 's/^[[:space:]]*//' | LC_ALL=C sort -u) || return 1
    # shellcheck disable=SC2086
    deps=$(port -q dependents $group | LC_ALL=C sort -u |
               LC_ALL=C comm -23 - <(printf '%s\n' $group | LC_ALL=C sort -u)) || return 1
    if [ -n "$deps" ]; then
        # shellcheck disable=SC2086
        linked=$(port -q contents $deps | sed 's/^[[:space:]]*//' | while IFS= read -r f; do
                     if [ -f "$f" ]; then printf '%s\0' "$f"; fi
                 done | macho_files | while IFS= read -r f; do
                     otool -L "$f" 2> /dev/null | awk 'NR > 1 {print $1}' || true
                 done | LC_ALL=C sort -u) || return 1
        hits=$(LC_ALL=C comm -12 <(echo "$linked") <(echo "$files")
               LC_ALL=C comm -12 <(echo "$linked" | awk -F/ '/^@/ {print $NF}' | LC_ALL=C sort -u) \
                                 <(echo "$files" | awk -F/ '{print $NF}' | LC_ALL=C sort -u))
    fi
    echo "=====$group: registered dependents: $(tr '\n' ' ' <<< "${deps:-none}"); linked: $(tr '\n' ' ' <<< "${hits:-nothing}")"
    [ -z "$hits" ]
}

# Uninstall every installed version of the ports given (-f: a stale registry dependent, see
# group_unused, would make "port uninstall" refuse).
uninstall_all() { # port...
    local p v
    for p in "$@"; do
        for v in $(port -q installed "$p" 2>/dev/null | awk '{print $2}'); do
            $PORT -f uninstall "$p" "$v"
        done
    done
}

# Print the installed ports ROOT... with the ports that only they need: the unrequested ports of
# their library and run dependency closure, and their build dependencies, whose registered
# dependents are all in that set (added until none is left; the registry, not the linkage, since
# many of them are used without being linked, e.g. as tools). The ports EXTRA are candidates even
# if requested.
exclusive_ports() { # "EXTRA..." ROOT...
    local extra=$1 set="" cands c r dependents changed=1
    shift
    for r in "$@"; do
        if [ -n "$(port -q installed "$r" 2>/dev/null)" ]; then set="$set $r"; fi
    done
    [ -n "$set" ] || return 0
    # shellcheck disable=SC2086 # one word per port
    cands=$({ for r in $set; do
                  port -q rdeps --no-build "$r" | sed 's/^[[:space:]]*//'
                  port -q info --line --depends_build "$r" | tr -s ', \t' '\n'
              done
            } | sed '/^$/d' | LC_ALL=C sort -u |
            LC_ALL=C comm -12 - <({ port -q echo unrequested | awk '{print $1}'; printf '%s\n' $extra; } |
                                 LC_ALL=C sort -u)) || return 1
    while [ "$changed" = 1 ]; do
        changed=0
        for c in $cands; do
            case " $set " in *" $c "*) continue ;; esac
            dependents=$(port -q dependents "$c" | LC_ALL=C sort -u) || return 1
            # shellcheck disable=SC2086 # one word per port
            if [ -z "$(LC_ALL=C comm -23 <(echo "$dependents" | sed '/^$/d') <(printf '%s\n' $set | LC_ALL=C sort -u))" ]; then
                set="$set $c"
                changed=1
            fi
        done
    done
    echo "${set# }"
}

# Uninstall qt5-qtwebengine, if nothing links it, with the ports that only it needed
# (exclusive_ports). fftw-3 and fftw-3-single are candidates even if requested: provision.sh
# installed them before openfx-gmic moved to pocketfft.
prune_qtwebengine() {
    local set
    [ -n "$(port -q installed qt5-qtwebengine 2>/dev/null)" ] || return 0
    group_unused qt5-qtwebengine || return 0
    set=$(exclusive_ports "fftw-3 fftw-3-single" qt5-qtwebengine) || return 1
    echo "===== uninstalling qt5-qtwebengine and the ports that only it needed: $set"
    # qt5-qtwebengine last, so that an interrupted run computes the rest again
    # shellcheck disable=SC2086
    uninstall_all ${set#qt5-qtwebengine } qt5-qtwebengine
}

# Uninstall poppler's PDF-signature backends of the SDKs made before the overlay's poppler
# dropped them (GPGME and NSS: gpgmepp and nss), once nothing links them, with the ports that only
# they needed (exclusive_ports: gpgme, libassuan, libgpg-error, gnupg2 and its chain, nspr).
prune_signature_ports() {
    local set
    group_unused gpgmepp nss || return 0
    set=$(exclusive_ports "" gpgmepp nss) || return 1
    echo "===== uninstalling poppler's former signature backends and the ports that only they needed: $set"
    # the roots last, so that an interrupted run computes the rest again
    # shellcheck disable=SC2046 # one word per port
    uninstall_all $(tr ' ' '\n' <<< "$set" | grep -vxE 'gpgmepp|nss') gpgmepp nss
}

# Update an existing SDK image: refresh MacPorts and the overlay, upgrade outdated ports.
step_update() {
    # resumable: "natron-sdk.sh create" re-runs the update while this marker exists
    date '+%F %T' > "$LOGDIR/update.pending"
    # MacPorts base: install the .pkg of MACPORTS_VERSION if it differs from the installed one
    step_macports
    # build for $macos_target, from source (also after a MacPorts upgrade)
    step_macports_conf
    ports_https_source
    step_sync
    overlay_check "; reintegrate it on the host first"
    # pinned ports first, so that their dependents are upgraded against the right versions
    step_pins
    # ImageMagick 6: no longer used (the DMG reads the background size with sips), for the images
    # created before step_libs dropped it; kept if another installed port still depends on it.
    # Before the outdated ports, so that it isn't upgraded first; every installed version, since
    # with several installed "port uninstall ImageMagick" refuses to choose.
    if port -q installed ImageMagick 2>/dev/null | grep -q . && [ -z "$(port -q dependents ImageMagick 2>/dev/null)" ]; then
        echo "===== uninstalling ImageMagick (6)"
        for v in $(port -q installed ImageMagick | awk '{print $2}'); do
            $PORT uninstall ImageMagick "$v"
        done
    fi
    # QtWebEngine: upgrade py$pyv-pyside2 to the overlay's (without QtWebEngine), then remove
    # qt5-qtwebengine with the ports that only it needed, before the outdated ports are listed.
    # The py$pyv-pyside2 of the SDKs made before links QtWebEngine, so bundled_ports would list
    # qt5-qtwebengine and its libraries, and they would be upgraded (on x86_64, where its new
    # revision has no archive, from source, for hours) only to be removed afterwards. The replaced
    # images go too: they are registered dependents of qt5-qtwebengine.
    if outdated_ports 2>/dev/null | grep -qx "py$pyv-pyside2"; then
        echo "===== upgrading py$pyv-pyside2"
        $PORT upgrade py$pyv-pyside2
    fi
    for v in $(port -q installed py$pyv-pyside2 2>/dev/null | awk '!/\(active\)/ {print $2}'); do
        $PORT -f uninstall py$pyv-pyside2 "$v"
    done
    prune_qtwebengine
    # qt5-qtsvg and qt5-qtimageformats, once the py$pyv-pyside2 above (rebuilt without QtSvg) no
    # longer links QtSvg (qt3d and qtdeclarative never linked them)
    if group_unused qt5-qtsvg qt5-qtimageformats; then
        echo "===== uninstalling qt5-qtsvg and qt5-qtimageformats (unused)"
        uninstall_all qt5-qtsvg qt5-qtimageformats
    fi
    # still there: something else links it (e.g. a py310-pyside2), and the upgrades below would
    # upgrade it (from source on x86_64) before the fixups step fails on it
    if [ -n "$(port -q installed qt5-qtwebengine 2>/dev/null)" ]; then
        echo "Error: qt5-qtwebengine is still installed: a port other than py$pyv-pyside2 links it (see the group_unused line above); remove that port, then run the update again"
        exit 1
    fi
    # Boost: boost191 alone (step_libs), for the images made with the "boost" meta-port (boost176)
    # and poppler +boost (boost188), before the outdated ports are listed, so that the other
    # Boosts aren't upgraded only to be removed; Natron is rebuilt against boost191 by the DMG build
    if ! port -q installed boost191 2>/dev/null | grep -q '(active)'; then
        echo "===== installing boost191"
        $PORT install boost191
    fi
    if port -q installed poppler 2>/dev/null | grep '(active)' | grep -q '+boost'; then
        echo "===== switching poppler to -boost"
        $PORT -n upgrade --enforce-variants poppler -boost
    fi
    prune_boosts
    # poppler without GPGME and NSS (the overlay's): upgrade it before the outdated ports are
    # listed, then remove its former signature backends, so that they aren't upgraded first
    if grep -qx poppler <<< "$(outdated_ports 2>/dev/null)"; then
        echo "===== upgrading poppler (without GPGME and NSS)"
        $PORT upgrade poppler
    fi
    prune_signature_ports
    # privoxy: part of the tart-only layer (tart_layer), installed on top of the SDK in the VMs
    # that use it, never in the SDK: uninstall it from the SDKs made before, before the outdated
    # ports are upgraded (an older privoxy would be upgraded with its +https_inspection, and
    # 4.2.0's openssl.c doesn't build against OpenSSL 4) and before the OpenSSL 3 rebuild below.
    # Then the ports that only its HTTPS inspection variant pulled in, if unrequested and unused.
    local pv pleft="" prequested
    if [ -n "$(port -q installed privoxy 2>/dev/null)" ]; then
        echo "===== uninstalling privoxy (tart-only, installed on top of the SDK by tart_layer)"
        uninstall_all privoxy
    fi
    prequested=$(port -q echo requested 2>/dev/null | awk '{print $1}') || prequested=""
    for pv in privoxy-pki-bundle apple-pki-bundle sf-pwgen; do
        if [ -n "$(port -q installed "$pv" 2>/dev/null)" ] && ! grep -qx "$pv" <<< "$prequested"; then
            pleft="$pleft $pv"
        fi
    done
    # shellcheck disable=SC2086 # one word per port
    if [ -n "$pleft" ] && group_unused $pleft; then
        echo "===== uninstalling the ports of privoxy's HTTPS inspection (unused):$pleft"
        uninstall_all $pleft
    fi
    # the tools that step_tools no longer installs (interactive ones, and keychain, which only a
    # build host with Jenkins' upload key uses), for the images created before, before the
    # outdated ports are upgraded: each one that no installed port depends on (expect before tcl,
    # which it depends on)
    local tp tdeps
    for tp in keychain tmux ncdu1 expect tcl; do
        [ -n "$(port -q installed "$tp" 2>/dev/null)" ] || continue
        tdeps=$(port -q dependents "$tp" 2>/dev/null) || continue
        if [ -z "$tdeps" ]; then
            echo "===== uninstalling $tp (no longer in the SDK, and no installed port depends on it)"
            uninstall_all "$tp"
        else
            echo "===== keeping $tp, which these installed ports depend on: $(tr '\n' ' ' <<< "$tdeps")"
        fi
    done
    local outdated bundled v
    outdated=$(outdated_ports)
    # BUNDLE_ONLY_REBUILD=1: only the outdated ports whose files go into the DMG, with the
    # dependencies that "port upgrade" upgrades with them. The other build tools stay at their
    # installed version, built from MacPorts' archives: on x86_64, the archives of a newer version
    # are often missing, and upgrading them all built about ten from source. One that a changed
    # dependency breaks is rebuilt once from source by step_rebuild_target. The sources of such a
    # port, when the DMG's licence step lists it (a file of the name of a bundled one), come from
    # the SDK's own sources (macos_sdk.sh sources, build-OSX-installer.sh: collect -P).
    if [ "$BUNDLE_ONLY_REBUILD" = 1 ] && [ -n "$outdated" ]; then
        bundled=$(bundled_ports)
        echo "===== outdated build tools left at their installed version: $(LC_ALL=C comm -23 <(echo "$outdated" | LC_ALL=C sort -u) <(echo "$bundled" | LC_ALL=C sort -u) | tr '\n' ' ')"
        outdated=$(LC_ALL=C comm -12 <(echo "$outdated" | LC_ALL=C sort -u) <(echo "$bundled" | LC_ALL=C sort -u))
    fi
    for p in $outdated; do
        echo "===== upgrading $p"
        $PORT upgrade "$p"
    done
    # FFmpeg 9's default +vmaf pulls libvmaf into the bundle: +natronmini no longer selects it,
    # but "upgrade" keeps the installed variants, so reinstall an ffmpeg that has +vmaf.
    # The marker makes an interrupted reinstall resumable (ffmpeg uninstalled but not reinstalled).
    if [ -f "$LOGDIR/ffmpeg-novmaf.pending" ] || port -q installed ffmpeg 2>/dev/null | grep '(active)' | grep -q '+vmaf'; then
        echo "===== reinstalling ffmpeg without +vmaf"
        touch "$LOGDIR/ffmpeg-novmaf.pending"
        # uninstall every installed version (e.g. an inactive 8.1.2 next to the active 9.x):
        # "port uninstall ffmpeg" refuses to choose when there are several
        for v in $(port -q installed ffmpeg 2>/dev/null | awk '{print $2}'); do
            $PORT -f uninstall ffmpeg "$v"
        done
        $PORT install ffmpeg +gpl2 +highbitdepth +natronmini
        rm -f "$LOGDIR/ffmpeg-novmaf.pending"
        # libvmaf is no longer needed by anything
        $PORT -N uninstall libvmaf 2>/dev/null || true
    fi
    # LibRaw's GPL3 demosaic pack (AMaZE): step_libs installs "libraw +gpl2 +gpl3", but step_pins
    # and "upgrade" keep the installed variants, so reinstall a libraw without +gpl3 (installing
    # the other variant of the same version activates it in place of the old one). The marker
    # makes an interrupted reinstall resumable.
    if [ -f "$LOGDIR/libraw-gpl3.pending" ] || ! port -q installed libraw 2>/dev/null | grep '(active)' | grep -q '+gpl3'; then
        echo "===== reinstalling libraw +gpl2 +gpl3"
        touch "$LOGDIR/libraw-gpl3.pending"
        $PORT install libraw +gpl2 +gpl3
        if ! port -q installed libraw | grep '(active)' | grep -q '+gpl2+gpl3'; then
            echo "Error: libraw +gpl2 +gpl3 is not active after its reinstall"
            exit 1
        fi
        rm -f "$LOGDIR/libraw-gpl3.pending"
    fi
    # COMMERCIAL builds: LGPL FFmpeg, LibRaw and libheif (images made before these subports)
    for p in ffmpeg-lgpl libraw-lgpl libheif-lgpl; do
        if ! port -q installed "$p" 2>/dev/null | grep -q '(active)'; then
            echo "===== installing $p"
            $PORT install "$p"
        fi
    done
    step_python_migrate
    # The ports that the SDK no longer needs, for the images created before (qt5-qtwebengine went
    # above), if still installed and unused: NumPy (step_python_migrate built openimageio without
    # its python variant; the registry still lists it as a dependency of py$pyv-$pyside, which
    # only uses it if it is there), then the GCC runtime that its +gfortran variants pulled in,
    # onetbb and openvdb (openimageio is built without TBB and OpenVDB); wget (step_tools), the
    # qt5 meta-port (step_python_qt) and vala +valadoc's graphviz (step_libs), with the ports
    # that only they needed; and the MacPorts clang that ImageMagick7 pulled in before
    # MP_PORT_OPTIONS built it with clang-$clang_version.
    local images gcc_ports v
    if group_unused py$pyv-numpy py$pyv-oldest-supported-numpy; then
        echo "===== uninstalling NumPy (unused)"
        uninstall_all py$pyv-numpy py$pyv-oldest-supported-numpy
    fi
    for p in wget qt5; do
        if [ -n "$(port -q installed "$p" 2>/dev/null)" ] && [ -z "$(port -q dependents "$p" 2>/dev/null)" ]; then
            echo "===== uninstalling $p and the ports that only it needed"
            $PORT uninstall --follow-dependencies "$p"
        fi
    done
    images=$(port -q installed vala 2>/dev/null) || images=""
    if awk '/\(active\)/ && /\+valadoc/ {ok = 1} END {exit !ok}' <<< "$images"; then
        echo "===== reinstalling vala without valadoc"
        $PORT install vala -valadoc
    fi
    for v in $(port -q installed vala 2>/dev/null | awk '!/\(active\)/ && /\+valadoc/ {print $2}'); do
        $PORT -f uninstall vala "$v"
    done
    if [ -n "$(port -q installed graphviz 2>/dev/null)" ] && [ -z "$(port -q dependents graphviz 2>/dev/null)" ]; then
        echo "===== uninstalling graphviz and the ports that only it needed"
        $PORT uninstall --follow-dependencies graphviz
    fi
    if [ "$clang_version" != 17 ] && group_unused clang-17 llvm-17; then
        echo "===== uninstalling clang-17 and llvm-17 (unused)"
        uninstall_all clang-17 llvm-17 clang_select-17 llvm_select-17
    fi
    gcc_ports=$(port -q installed 2>/dev/null | awk -v re="^($gcc_ports_re)\$" '$1 ~ re {print $1}' | LC_ALL=C sort -u) || gcc_ports=""
    # shellcheck disable=SC2086 # one word per port
    if [ -n "$gcc_ports" ] && group_unused $gcc_ports; then
        echo "===== uninstalling the GCC runtime (unused): $(tr '\n' ' ' <<< "$gcc_ports")"
        uninstall_all $gcc_ports
    fi
    if group_unused openvdb onetbb; then
        echo "===== uninstalling onetbb and openvdb (unused)"
        uninstall_all openvdb onetbb
    fi
    # giflib 5 from Natron's overlay (before it was dropped): upstream's giflib is the older 4.2.3,
    # so it is never outdated, and giflib5 replaces it
    if port -q installed giflib 2>/dev/null | grep -q '@5\.' && group_unused giflib; then
        echo "===== uninstalling giflib 5 (the overlay's former port, unused)"
        uninstall_all giflib
    fi
    # giflib5, which upstream's libjxl pulled in: the overlay's libjxl, upgraded above, links
    # giflib6, the SDK's only libgif.7.dylib
    if group_unused giflib5; then
        echo "===== uninstalling giflib5 (unused: the overlay's libjxl uses giflib6)"
        uninstall_all giflib5
    fi
    # zstdConfig.cmake, which upstream's minizip-ng pulled in: the overlay's, upgraded above,
    # doesn't need it, and the qt6 ports can't be built while it is active
    if group_unused zstdConfig.cmake; then
        echo "===== uninstalling zstdConfig.cmake (unused: the overlay's minizip-ng doesn't need it)"
        uninstall_all zstdConfig.cmake
    fi
    # OpenColorIO 1, for the images created before step_libs dropped it (nothing links it; it
    # pulled in tinyxml 2.6.2, which has known CVEs), with tinyxml if nothing else uses it
    if group_unused opencolorio1 tinyxml; then
        echo "===== uninstalling opencolorio1 and tinyxml (unused)"
        uninstall_all opencolorio1 tinyxml
    elif group_unused opencolorio1; then
        echo "===== uninstalling opencolorio1 (unused)"
        uninstall_all opencolorio1
    fi
    # OpenSSL 3, for the images created before the overlay's openssl shim selected OpenSSL 4. The
    # ports that linked it through the shim record libexec/openssl3's install names, which stay
    # valid while openssl3 is installed, so rev-upgrade doesn't rebuild them: rebuild the shim's
    # dependents that still link libexec/openssl3 (INSTALL_MACOS.md), then uninstall openssl3 if
    # nothing uses it. build-OSX-installer.sh fails if the app links OpenSSL 3.
    local p stale=""
    for p in $(port -q dependents openssl 2>/dev/null); do
        # Under pipefail: otool fails on the scripts in bin/, and grep -q would kill it with
        # SIGPIPE, so the inner pipeline's status is ignored and grep reads all its input.
        if { port -q contents "$p" | grep -E '\.(dylib|so)$|/bin/[^/]+$' |
                xargs otool -L 2>/dev/null || true; } | grep 'libexec/openssl3/' >/dev/null; then
            stale="$stale $p"
        fi
    done
    if [ -n "$stale" ]; then
        echo "===== rebuilding the ports that still link OpenSSL 3:$stale"
        # shellcheck disable=SC2086 # one word per port
        $PORT -n upgrade --force $stale
    fi
    if group_unused openssl3; then
        echo "===== uninstalling openssl3 (unused)"
        uninstall_all openssl3
    fi
    # ImageMagick 7 for openfx-arena (Natron 2.6), for the images created before step_libs had it
    if ! port -q installed ImageMagick7 2>/dev/null | grep -q '+natron.*(active)'; then
        echo "===== installing ImageMagick7 +natron"
        $PORT install ImageMagick7 +natron -x11 -openexr
    fi
    # Google Test, for the images created before step_tools had it
    if ! port -q installed gtest 2>/dev/null | grep -q '(active)'; then
        echo "===== installing gtest"
        $PORT install gtest
    fi
    # rebuild OSMesa/LLVM if missing, not the versions of step_osmesa, or built for a newer macOS
    # (delete /opt/osmesa/lib to force a rebuild)
    step_osmesa
    rm -f "$LOGDIR/update.pending"
}

# Shrink the image (build directories, downloaded sources), and remove the sources synced
# from the host so that a pushed image only contains what the steps installed.
# The port archives in /opt/local/var/macports/software are kept (needed to re-activate ports).
step_cleanup() {
    sudo port -q clean --all installed || true
    sudo rm -rf /opt/local/var/macports/distfiles/* /opt/local/var/macports/build/*
    rm -rf "$OSMESA_SRC/build" "$NATRON" "$OSMESA_SRC"
    df -h /
}

# Natron, the plug-ins and the DMG (build-dmg.sh, which is not part of the SDK key), through the
# proxy of this VM
step_build() {
    start_http_proxy
    env NATRON="$NATRON" WORKSPACE="$WORKSPACE" MKJOBS="$JOBS" NATRON_MACOS_MIN="$macos_target" \
        bash "$NATRON/tools/tart/build-dmg.sh"
}

SDK_STEPS="disk nobrew clt macports macports_conf overlay sync pins osmesa compiler tools libs python_qt dmgtools rebuild_target fixups"
# steps that are never marked done (they are meant to be re-run)
NO_MARKER_STEPS="disk macports_conf sync pins rebuild_target update fixups cleanup build"
mkdir -p "$LOGDIR"
# REDO="step ...": forget that these steps were done (e.g. after fixing a step)
for s in ${REDO:-}; do rm -f "$LOGDIR/$s.done"; done
steps=${*:-$SDK_STEPS}
# an interrupted "update" is finished before the other steps (natron-sdk.sh create resumes it)
if [ -z "${*:-}" ] && [ -f "$LOGDIR/update.pending" ]; then steps="update $steps"; fi
for s in $steps; do
    if [ -f "$LOGDIR/$s.done" ]; then echo "== $s: already done"; continue; fi
    mark=1; case " $NO_MARKER_STEPS " in *" $s "*) mark=0 ;; esac
    echo "== $s: started $(date '+%F %T') (log: $LOGDIR/$s.log)"
    # not in an "if": bash ignores set -e inside a tested subshell, which would hide failures
    set +e
    ( set -ex; "step_$s" ) > "$LOGDIR/$s.log" 2>&1
    rc=$?
    set -e
    if [ "$rc" = 0 ]; then
        [ "$mark" = 0 ] || date '+%F %T' > "$LOGDIR/$s.done"
        echo "== $s: OK $(date '+%F %T')"
    else
        echo "== $s: FAILED $(date '+%F %T'), last lines of $LOGDIR/$s.log:"
        tail -30 "$LOGDIR/$s.log"
        exit 1
    fi
done
echo "== all requested steps done"
