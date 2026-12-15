# SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

# One image for every role of a SIL Kit simulation: libSilKit.so, the utilities
# (sil-kit-registry, sil-kit-system-controller, sil-kit-monitor) and the demos.
# The command selects the role, see compose.yaml and docs/demos/docker.rst.
#
# Three targets:
#
#   release (default)  SIL Kit from the GitHub release package (linux/amd64)
#   source             SIL Kit built from a clone of the repository, passed as
#                      the build context 'silkit-source'
#   package            SIL Kit from an unpacked package, e.g., of a CI build: the
#                      folder with bin/ and lib/, passed as the build context
#                      'silkit-package'
#
# From the repository root:
#
#   docker build -t sil-kit-demos:release Demos/docker
#   docker build -t sil-kit-demos:source --target source --build-context silkit-source=. Demos/docker
#   docker build -t sil-kit-demos:package --target package --build-context silkit-package=<folder with bin and lib> Demos/docker

ARG BASE_IMAGE=ubuntu:24.04

# --- The release package, checked against the SHA-256 in the release's SHA256 file.
FROM ${BASE_IMAGE} AS release-package
ARG TARGETARCH
ARG SILKIT_VERSION=5.0.8
ARG SILKIT_SHA256=b1dc751c9a44b9dd4a8822b085162a050f3293ff571fbdc9f132b7807ddebbe8
RUN if [ "${TARGETARCH}" != "amd64" ]; then \
        echo "The SIL Kit release packages are for amd64 only." \
             "Build with '--target source', or for '--platform linux/amd64'." >&2; \
        exit 1; \
    fi
ADD --checksum=sha256:${SILKIT_SHA256} \
    https://github.com/vectorgrp/sil-kit/releases/download/v${SILKIT_VERSION}/SilKit-${SILKIT_VERSION}-ubuntu-24.04-x86_64-gcc.zip \
    /tmp/silkit.zip
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends unzip \
 && unzip -q /tmp/silkit.zip "*/SilKit/bin/*" "*/SilKit/lib/libSilKit.so" -d /tmp/silkit \
 && mkdir -p /opt/silkit \
 && mv /tmp/silkit/SilKit-${SILKIT_VERSION}-*/SilKit/bin /tmp/silkit/SilKit-${SILKIT_VERSION}-*/SilKit/lib /opt/silkit/

# --- SIL Kit built from the sources. This stage also serves as a build
# environment for your own participants: headers and CMake package are in
# /opt/silkit (find_package(SilKit CONFIG)).
FROM ${BASE_IMAGE} AS build
ARG TARGETARCH
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        cmake g++ ninja-build \
 && rm -rf /var/lib/apt/lists/*
# The build directory is a cache mount, so a rebuild only compiles what changed.
RUN --mount=type=bind,from=silkit-source,target=/src \
    --mount=type=cache,id=sil-kit-build-${TARGETARCH},target=/build \
    if [ ! -f /src/SilKit/CMakeLists.txt ] || [ ! -f /src/ThirdParty/fmt/CMakeLists.txt ]; then \
        echo "The source target needs a clone of the SIL Kit repository with its submodules" \
             "(git submodule update --init --recursive)." >&2; \
        exit 1; \
    fi \
 && cmake -S /src -B /build -G Ninja \
        -D CMAKE_BUILD_TYPE=Release \
        -D CMAKE_INSTALL_PREFIX=/opt/silkit \
        -D CMAKE_INSTALL_LIBDIR=lib \
        -D SILKIT_BUILD_DEMOS=ON \
        -D SILKIT_BUILD_UTILITIES=ON \
        -D SILKIT_BUILD_TESTS=OFF \
 && cmake --build /build \
 && cmake --install /build

# --- The runtime, shared by all targets. tini runs as PID 1 and forwards
# SIGTERM, so 'docker stop' and 'docker compose down' stop the simulation.
FROM ${BASE_IMAGE} AS runtime
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends tini \
 && rm -rf /var/lib/apt/lists/*
ENTRYPOINT ["/usr/bin/tini", "--"]
CMD ["sil-kit-registry", "--listen-uri", "silkit://0.0.0.0:8500"]

FROM runtime AS source
COPY --from=build /opt/silkit/lib/libSilKit.so /usr/local/lib/
COPY --from=build /opt/silkit/bin/ /usr/local/bin/
RUN ldconfig

FROM runtime AS package
COPY --from=silkit-package lib/libSilKit.so /usr/local/lib/
COPY --from=silkit-package bin/ /usr/local/bin/
RUN ldconfig

# The last stage is the default target.
FROM runtime AS release
COPY --from=release-package /opt/silkit/lib/libSilKit.so /usr/local/lib/
COPY --from=release-package /opt/silkit/bin/ /usr/local/bin/
RUN ldconfig
