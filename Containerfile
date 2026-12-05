# SPDX-License-Identifier: LGPL-2.1-or-later
# Build and test environment: native build + tests, and the cross build for
# 32-bit ARM (soft-float ABI) webOS userlands.
#   podman build -t webos-dovi-l5fix-build .
FROM docker.io/library/ubuntu:24.04

ARG RUST_VERSION=1.90.0
ARG CARGO_C_VERSION=v0.10.28
ARG CARGO_C_SHA256=debde8114216946e3f48cd8ec0c92e79734ec728baacd73e99d2889b56f18b3b
ARG DOVI_TOOL_VERSION=2.3.4
ARG DOVI_TOOL_SHA256=1844258e13c26607b32224bf1fa82b595d3b35949f5467405fda560daad32b3f

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      build-essential pkg-config git ca-certificates curl xz-utils \
      libgstreamer1.0-dev gstreamer1.0-tools gstreamer1.0-plugins-base gstreamer1.0-plugins-good \
      gcc-arm-linux-gnueabi binutils-arm-linux-gnueabi libc6-dev-armel-cross \
      ffmpeg mkvtoolnix \
    && rm -rf /var/lib/apt/lists/*

ENV RUSTUP_HOME=/opt/rustup CARGO_HOME=/opt/cargo PATH=/opt/cargo/bin:$PATH
RUN curl -fsSL https://sh.rustup.rs | sh -s -- -y --profile minimal \
      --default-toolchain "$RUST_VERSION" --target armv7-unknown-linux-gnueabi \
    && chmod -R a+rwX /opt/rustup /opt/cargo

RUN cd /tmp \
    && curl -fsSLO "https://github.com/lu-zero/cargo-c/releases/download/$CARGO_C_VERSION/cargo-c-x86_64-unknown-linux-musl.tar.gz" \
    && echo "$CARGO_C_SHA256  cargo-c-x86_64-unknown-linux-musl.tar.gz" | sha256sum -c - \
    && tar xzf cargo-c-x86_64-unknown-linux-musl.tar.gz -C /opt/cargo/bin \
    && curl -fsSLO "https://github.com/quietvoid/dovi_tool/releases/download/$DOVI_TOOL_VERSION/dovi_tool-$DOVI_TOOL_VERSION-x86_64-unknown-linux-musl.tar.gz" \
    && echo "$DOVI_TOOL_SHA256  dovi_tool-$DOVI_TOOL_VERSION-x86_64-unknown-linux-musl.tar.gz" | sha256sum -c - \
    && tar xzf "dovi_tool-$DOVI_TOOL_VERSION-x86_64-unknown-linux-musl.tar.gz" -C /usr/local/bin \
    && rm -f /tmp/*.tar.gz
