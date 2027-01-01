#!/usr/bin/env bash
# Runs every check on Linux: formatting, both compilers, sanitizers and static analysis.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."

scripts/format.sh --check

# Each compiler gets its own build tree; CMake cannot switch compilers in place.
for compiler in g++ clang++-18; do
  for preset in debug release; do
    build_dir="build/check/${compiler}-${preset}"
    CXX=${compiler} cmake --preset "${preset}" -B "${build_dir}"
    cmake --build "${build_dir}"
    ctest --test-dir "${build_dir}" --output-on-failure --no-tests=error
  done
done

for preset in asan-ubsan tsan tidy; do
  CXX=clang++-18 cmake --workflow --preset "${preset}"
done

# The example as a separate project that uses ZeroMetal.
cmake -S examples/custom-controller -B build/check/example -G Ninja
cmake --build build/check/example

echo "All checks passed."
