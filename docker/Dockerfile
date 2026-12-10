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
RUN if [ "${VWHDD_GUI}" = ON ]; then set --; else set -- -Pnogui; fi \
    && dpkg-buildpackage -us -uc -b "$@" \
    && mkdir -p /debs \
    && mv ../*.deb /debs/

FROM scratch AS out
COPY --from=build /debs/ /
