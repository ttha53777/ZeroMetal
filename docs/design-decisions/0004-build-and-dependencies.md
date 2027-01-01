# 0004: CMake presets, one toolchain script, no runtime dependencies

Status: accepted. The rule against runtime dependencies is replaced by
[0005](0005-configuration-format.md).

## Context

Container, VM and CI builds should agree, and contributors use ARM64 and x86-64.

## Decision

- CMake with Ninja and presets; flags are set per target.
- `scripts/install-deps.sh` is the only list of system packages, used by all three environments.
- GoogleTest is fetched at a pinned release verified by SHA-256 and built with the project's flags.
  It is the only third-party code, and is used by tests only.
- Docker for everyday development, a Lima VM where SocketCAN is needed.

## Consequences

The first configure needs network access. Package versions within Ubuntu 24.04 are not pinned, so
image rebuilds can pick up patch updates.
