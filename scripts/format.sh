#!/usr/bin/env bash
# Formats all C++ sources, or with --check reports violations without modifying files.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."

clang_format=${CLANG_FORMAT:-$(command -v clang-format-18 || command -v clang-format || true)}
if [[ -z ${clang_format} ]]; then
  echo "clang-format not found; run this inside the development container" >&2
  exit 1
fi

mode=(-i)
if [[ ${1:-} == --check ]]; then
  mode=(--dry-run --Werror)
fi

find benchmarks cli ecus examples gateway include src tests \
  -name build -prune -o -type f \( -name '*.cpp' -o -name '*.hpp' \) -print0 |
  xargs -0 "${clang_format}" "${mode[@]}"
