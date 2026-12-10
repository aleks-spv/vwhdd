ARG BASE_IMAGE=linuxdeepin/deepin:25

FROM ${BASE_IMAGE} AS build
# OFF: only the vwhdd (TUI/CLI) package, Qt is not even installed.
ARG VWHDD_GUI=ON
ENV DEBIAN_FRONTEND=noninteractive
# hadolint ignore=DL3008
RUN if [ "${VWHDD_GUI}" = ON ]; then set -- qt6-base-dev; else set --; fi \
    && apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential \
        debhelper \
        devscripts \
        cmake \
        pkgconf \
        libncurses-dev \
        "$@" \
    && rm -rf /var/lib/apt/lists/*
COPY . /src
WORKDIR /src
# Set by build-packages.sh from the host git checkout (version.sh); empty -> VERSION file.
ARG VWHDD_VERSION=
ENV VWHDD_VERSION=${VWHDD_VERSION}
# The package version comes from debian/changelog: add an entry for this build
# so that installing a newer build upgrades the installed one.
RUN ver="$(sh version.sh)" \
    && if [ "$(dpkg-parsechangelog -S Version)" != "${ver}" ]; then \
        { printf 'vwhdd (%s) unstable; urgency=medium\n\n  * Build %s.\n\n -- vwhdd maintainers <vwhdd@localhost>  %s\n\n' \
            "${ver}" "${ver}" "$(date -R)"; cat debian/changelog; } > /tmp/changelog \
        && mv /tmp/changelog debian/changelog; \
    fi \
    && if [ "${VWHDD_GUI}" = ON ]; then set --; else set -- -Pnogui; fi \
    && DEB_BUILD_OPTIONS=noautodbgsym dpkg-buildpackage -us -uc -b "$@" \
    && mkdir -p /debs \
    && mv ../*.deb /debs/

FROM scratch AS out
COPY --from=build /debs/ /
