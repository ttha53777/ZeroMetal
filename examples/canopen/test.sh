#!/usr/bin/env bash
# Runs every scenario and requires the expected result of each, also that the one without monitoring fails.
# Usage: test.sh <path of zerometal>
set -euo pipefail

zerometal=$(realpath "$1")
cd "$(dirname "${BASH_SOURCE[0]}")"
events=$(mktemp -d)
trap 'rm -r "${events}"' EXIT

expect() {
  local scenario=$1 expected=$2 status
  for attempt in 1 2 3; do
    status=0
    "${zerometal}" boot "${scenario}.json" --events "${events}/${scenario}-${attempt}.jsonl" || status=$?
    # Status 3 means that this machine stalled or its clock was set, so the run shows nothing.
    if [[ ${status} != 3 ]]; then
      break
    fi
  done
  # A run also fails for other reasons, such as a program that ended.
  if [[ ${status} != "${expected}" ]] || ! grep -q '"run_ended","clean":true' "${events}/${scenario}-${attempt}.jsonl"; then
    echo "${scenario}: status ${status}, expected ${expected} and a clean run" >&2
    exit 1
  fi
  echo "${scenario}: status ${status}, as expected"
}

expect silence 0
expect crash 0
expect healthy 0
expect not-configured 1
