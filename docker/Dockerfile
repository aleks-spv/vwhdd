ARG BASE_IMAGE=linuxdeepin/deepin:25

FROM ${BASE_IMAGE} AS build
ENV DEBIAN_FRONTEND=noninteractive
# hadolint ignore=DL3008
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential \
        debhelper \
        devscripts \
        cmake \
        pkgconf \
        libncurses-dev \
        qt6-base-dev \
    && rm -rf /var/lib/apt/lists/*
COPY . /src
WORKDIR /src
RUN dpkg-buildpackage -us -uc -b \
    && mkdir -p /debs \
    && mv ../*.deb /debs/

FROM scratch AS out
COPY --from=build /debs/ /
