#!/usr/bin/env bash
# Installs the Linux toolchain on Ubuntu 24.04. Shared by the container, the VM and CI
# so that all three use the same tool versions. Run as root.
set -euo pipefail

export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends \
  build-essential \
  can-utils \
  ca-certificates \
  clang-18 \
  clang-format-18 \
  clang-tidy-18 \
  cmake \
  git \
  iproute2 \
  libclang-rt-18-dev \
  ninja-build
