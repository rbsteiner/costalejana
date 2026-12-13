#!/usr/bin/env bash
# Configures, builds and runs every automated test layer that exists so far
# (SPEC 4.6). Prints a summary: build errors and failing tests only.
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$repo_root"

preset="${PRESET:-debug}"
log_dir="build/$preset/logs"
mkdir -p "$log_dir"

if ! cmake --preset "$preset" >"$log_dir/configure.log" 2>&1; then
    echo "test: configure failed (full log: $log_dir/configure.log)" >&2
    grep -E "Error|error" "$log_dir/configure.log" | head -20 >&2
    exit 1
fi

if ! cmake --build --preset "$preset" >"$log_dir/build.log" 2>&1; then
    echo "test: build failed (full log: $log_dir/build.log)" >&2
    grep -E "error:|FAILED:" "$log_dir/build.log" | head -20 >&2
    exit 1
fi

# Unit and render tests (Catch2, registered with CTest).
if ! ctest --test-dir "build/$preset" --output-on-failure >"$log_dir/ctest.log" 2>&1; then
    echo "test: unit or render tests failed (full log: $log_dir/ctest.log)" >&2
    grep -E "Failed|FAILED|REQUIRE|CHECK|with expansion" -A2 "$log_dir/ctest.log" | head -40 >&2
    exit 1
fi

echo "test: unit and render $(grep -E 'tests passed' "$log_dir/ctest.log")"
