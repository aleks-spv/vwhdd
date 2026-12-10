#!/usr/bin/env bash
# Build vwhdd packages (deb, rpm, AppImage) inside Docker and copy them to ./dist.
set -euo pipefail

usage() {
    echo "usage: $0 [deb|rpm|appimage|all] [--tui-only]" >&2
    echo "  deb       .deb packages       (DEB_BASE_IMAGE, default: linuxdeepin/deepin:25)" >&2
    echo "  rpm       .rpm packages       (RPM_BASE_IMAGE, default: fedora:latest)" >&2
    echo "  appimage  AppImage            (APPIMAGE_BASE_IMAGE, default: debian:12)" >&2
    echo "  all       every format above (default)" >&2
    echo "  --tui-only  console TUI/CLI only, built without Qt (for servers):" >&2
    echo "              vwhdd .deb/.rpm without vwhdd-gui, vwhdd-tui-*.AppImage" >&2
}

format=all
gui=ON
for arg in "$@"; do
    case "${arg}" in
        -h | --help)
            usage
            exit 0
            ;;
        --tui-only) gui=OFF ;;
        deb | rpm | appimage | all) format="${arg}" ;;
        *)
            echo "error: unknown argument '${arg}'" >&2
            usage
            exit 1
            ;;
    esac
done

if ! command -v docker >/dev/null 2>&1; then
    echo "error: docker is not installed or not in PATH; install Docker to build packages" >&2
    exit 1
fi

cd "$(dirname "$0")"

# One version for every package and binary, computed here because the build
# images have no git. Each new commit gets a higher version, so installing a
# fresh build upgrades the old one. Override: VWHDD_VERSION=1.2.3 ./build-packages.sh
version="$(sh version.sh .)"
# The version above already carries the git info; buildx's own provenance lookup
# only warns when git refuses a checkout owned by another user.
export BUILDX_GIT_INFO=false
echo "vwhdd version: ${version}"

build_image() {
    local dockerfile="$1"
    local base_image="$2"
    docker buildx build \
        -f "${dockerfile}" \
        --build-arg "BASE_IMAGE=${base_image}" \
        --build-arg "VWHDD_GUI=${gui}" \
        --build-arg "VWHDD_VERSION=${version}" \
        --target out \
        --output type=local,dest=dist \
        .
}

build_deb() {
    build_image docker/Dockerfile "${DEB_BASE_IMAGE:-linuxdeepin/deepin:25}"
    shopt -s nullglob
    local debs=(dist/*.deb)
    shopt -u nullglob
    if ((${#debs[@]} == 0)); then
        echo "error: no .deb packages found in dist/" >&2
        exit 1
    fi
}

build_rpm() {
    build_image docker/Dockerfile.rpm "${RPM_BASE_IMAGE:-fedora:latest}"
}

build_appimage() {
    build_image docker/Dockerfile.appimage "${APPIMAGE_BASE_IMAGE:-debian:12}"
}

# Drop older builds of the formats being rebuilt, so dist/vwhdd_*.deb matches one version.
mkdir -p dist
case "${format}" in
    deb) rm -f dist/*.deb ;;
    rpm) rm -f dist/*.rpm ;;
    appimage) rm -f dist/*.AppImage ;;
    all) rm -f dist/*.deb dist/*.rpm dist/*.AppImage ;;
esac

case "${format}" in
    deb) build_deb ;;
    rpm) build_rpm ;;
    appimage) build_appimage ;;
    all)
        build_deb
        build_rpm
        build_appimage
        ;;
esac

shopt -s nullglob
artifacts=(dist/*)
shopt -u nullglob
if ((${#artifacts[@]} == 0)); then
    echo "error: no packages found in dist/" >&2
    exit 1
fi
printf '%s\n' "${artifacts[@]}"
