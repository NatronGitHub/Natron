#!/bin/sh
# Build the Rocky Linux Natron SDK image for one architecture.
#
# Usage: ./build.sh [amd64|arm64]
#
# The image is built on Rocky Linux 9, the Natron 2.6 baseline (ROCKY=9, the only value).
# The architecture defaults to the one of the docker host. Building for another
# architecture works through emulation (qemu/binfmt), but is very slow.
# DOCKER can be set to another docker-compatible command, e.g. DOCKER=podman.
# Extra "docker build" arguments can be given in DOCKER_BUILD_ARGS, e.g.
# DOCKER_BUILD_ARGS=--no-cache.
# PREPARE_ONLY=1 only prepares the build context (the scripts and the Dockerfile, in this
# directory), without building: .github/workflows/linux_packages.yml builds it in stages
# (see split-stages.sh).
# The image gets the directions to its source: /opt/Natron-sdk/SOURCES.txt and the manifest
# /opt/Natron-sdk.sources.tar.xz (tools/license/source-archive.sh collect -S, at the commit of
# this checkout, which must be a git checkout), and the label org.natrongithub.sdk.sources.
# Nothing is pushed: the commands to publish the image are printed at the end.
set -e
cd "$(dirname "$0")"
DOCKER="${DOCKER:-docker}"

PLATFORM_ARCH="${1:-}"
if [ -z "$PLATFORM_ARCH" ]; then
    # docker, then podman, then the local machine
    PLATFORM_ARCH="$($DOCKER info --format '{{.Architecture}}' 2>/dev/null || true)"
    case "$PLATFORM_ARCH" in
        ''|'<no value>') PLATFORM_ARCH="$($DOCKER info --format '{{.Host.Arch}}' 2>/dev/null || true)" ;;
    esac
    case "$PLATFORM_ARCH" in
        ''|'<no value>') PLATFORM_ARCH="$(uname -m)" ;;
    esac
fi
case "$PLATFORM_ARCH" in
    amd64|x86_64) PLATFORM_ARCH=amd64 ;;
    arm64|aarch64) PLATFORM_ARCH=arm64 ;;
    *) echo "Error: unsupported architecture: $PLATFORM_ARCH (use amd64 or arm64)" >&2; exit 1 ;;
esac

cp  ../../jenkins/*.sh .
(cd ../../jenkins/; tar cf - include) | tar xf -
export ROCKY="${ROCKY:-9}"
LABEL="natrongithub/natron-sdk-rockylinux${ROCKY}"
# The Dockerfile is the same for all architectures: the base image is multi-arch,
# and the build scripts take the architecture from uname -m.
env GEN_DOCKERFILE=1 ../../jenkins/include/scripts/build-Linux-sdk.sh > Dockerfile
# The directions to the source of the SDK (GPL-3.0 section 6(d)), from one collect -S run: the
# SOURCES.txt at the root of SDK_HOME, where the SDK archive (linux_packages.yml, sdk_archive,
# which makes it from this image) has it; the manifest that the maintainer stages on SourceForge
# (sdk-source-mirror.rst) as /opt/Natron-sdk.sources.tar.xz, which sdk_archive publishes with the
# archive; and the label org.natrongithub.sdk.sources, which names the file and the folder.
case "$PLATFORM_ARCH" in amd64) SDK_ARCH=x86_64 ;; *) SDK_ARCH=aarch64 ;; esac
rm -rf natron-sdk-sources
../../license/source-archive.sh collect -S -p linux -a "$SDK_ARCH" -n ../../.. \
    -o natron-sdk-sources/sources -s natron-sdk-sources/SOURCES.txt
tar -C natron-sdk-sources/sources -cJf natron-sdk-sources/sources.tar.xz .
rm -rf natron-sdk-sources/sources
SOURCES_URL="$(grep -o 'https://sourceforge\.net/[^ ]*/Natron-[0-9a-f]*/' natron-sdk-sources/SOURCES.txt)"
cat >> Dockerfile <<EOF
COPY natron-sdk-sources/SOURCES.txt /opt/Natron-sdk/SOURCES.txt
COPY natron-sdk-sources/sources.tar.xz /opt/Natron-sdk.sources.tar.xz
LABEL org.natrongithub.sdk.sources="/opt/Natron-sdk/SOURCES.txt: where to get the source code, $SOURCES_URL"
EOF
if [ "${PREPARE_ONLY:-}" = 1 ]; then
    echo "Build context and Dockerfile ready in $(pwd)"
    exit 0
fi
# shellcheck disable=SC2086
$DOCKER build --platform "linux/${PLATFORM_ARCH}" ${DOCKER_BUILD_ARGS:-} -t "${LABEL}:latest-${PLATFORM_ARCH}" .
DATE="$(date -u +%Y%m%d)"
echo "Built ${LABEL}:latest-${PLATFORM_ARCH}"
echo
echo "To publish it, execute:"
echo "$DOCKER login docker.io"
echo "$DOCKER tag ${LABEL}:latest-${PLATFORM_ARCH} ${LABEL}:${DATE}-${PLATFORM_ARCH}"
echo "$DOCKER push ${LABEL}:latest-${PLATFORM_ARCH}"
echo "$DOCKER push ${LABEL}:${DATE}-${PLATFORM_ARCH}"
echo
echo "Once both the amd64 and the arm64 images are pushed, create and push the multi-arch tags:"
case "$DOCKER" in
    *podman*)
        for tag in latest "$DATE"; do
            echo "podman manifest create ${LABEL}:${tag} docker://docker.io/${LABEL}:${tag}-amd64 docker://docker.io/${LABEL}:${tag}-arm64"
            echo "podman manifest push --all ${LABEL}:${tag} docker://docker.io/${LABEL}:${tag}"
        done
        ;;
    *)
        for tag in latest "$DATE"; do
            echo "docker manifest create ${LABEL}:${tag} ${LABEL}:${tag}-amd64 ${LABEL}:${tag}-arm64"
            echo "docker manifest push ${LABEL}:${tag}"
        done
        ;;
esac
