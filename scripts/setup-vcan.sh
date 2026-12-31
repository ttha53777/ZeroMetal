#!/usr/bin/env bash
# Creates and brings up a virtual CAN interface (default: vcan0). Run as root on a Linux
# kernel built with CAN support; Docker Desktop's kernel is not.
set -euo pipefail

interface=${1:-vcan0}

if ! ip link show "${interface}" >/dev/null 2>&1; then
  modprobe vcan 2>/dev/null || true
  if ! ip link add dev "${interface}" type vcan; then
    echo "Cannot create ${interface}: kernel $(uname -r) has no vcan support." >&2
    echo "On Ubuntu, install linux-modules-extra-$(uname -r). See docs/development.md." >&2
    exit 1
  fi
fi

ip link set up "${interface}"
ip -details link show "${interface}"
