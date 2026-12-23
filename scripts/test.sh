#!/usr/bin/env bash
# Configures, builds and runs every automated test layer that exists so far
# (SPEC 4.6): unit and render tests, then pluginval. Prints a summary: build
# errors and failing tests only.
#
# By default it runs the debug preset and then the rtsan preset, which needs
# Homebrew LLVM (SPEC 4.5). PRESET=<name> runs only that preset. TEST_JOBS=<n>
# sets how many tests run at once (default: logical CPUs minus 2, at least 1).
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$repo_root"

llvm_clang="/opt/homebrew/opt/llvm/bin/clang++"

# Prints the first lines of a log that match. sed reads its whole input,
# unlike head, so grep never gets SIGPIPE, which pipefail would turn into
# exit code 141. A log with no match is not an error here.
print_matches() {
    local max_lines="$1"
    shift
    { grep "$@" || true; } | sed -n "1,${max_lines}p" >&2
}

run_preset() {
    local preset="$1"
    local log_dir="build/$preset/logs"
    mkdir -p "$log_dir"

    if [[ "$preset" == "rtsan" && ! -x "$llvm_clang" ]]; then
        echo "test: rtsan needs Homebrew LLVM at $llvm_clang (brew install llvm)" >&2
        exit 1
    fi

    if ! cmake --preset "$preset" >"$log_dir/configure.log" 2>&1; then
        echo "test [$preset]: configure failed (full log: $log_dir/configure.log)" >&2
        print_matches 20 -E "Error|error" "$log_dir/configure.log"
        exit 1
    fi

    if ! cmake --build --preset "$preset" >"$log_dir/build.log" 2>&1; then
        echo "test [$preset]: build failed (full log: $log_dir/build.log)" >&2
        print_matches 20 -E "error:|FAILED:" "$log_dir/build.log"
        exit 1
    fi

    # Unit and render tests (Catch2, registered with CTest), in parallel: each
    # test case is its own process, and run one after the other the suite
    # took over 35 minutes (PROCESS.md, slice 5 block 2).
    # The fast tier leaves out the tests tagged [slow] (long renders). A run
    # that finds no test at all fails instead of passing on nothing.
    local exclude=()
    if [[ "$tier" == "fast" ]]; then
        exclude=(--label-exclude '^slow$')
    fi
    if ! ctest --test-dir "build/$preset" --output-on-failure --no-tests=error --parallel "$jobs" \
        "${exclude[@]+"${exclude[@]}"}" >"$log_dir/ctest.log" 2>&1; then
        echo "test [$preset]: unit or render tests failed (full log: $log_dir/ctest.log)" >&2
        print_matches 40 -E "Failed|FAILED|REQUIRE|CHECK|with expansion|RealtimeSanitizer" -A2 \
            "$log_dir/ctest.log"
        exit 1
    fi

    echo "test [$preset, $tier]: unit and render $(grep -E 'tests passed' "$log_dir/ctest.log")"

    if [[ "$tier" == "full" ]]; then
        scripts/pluginval.sh "$preset"
    fi
}

# Parallel CTest jobs: TEST_JOBS if set, otherwise the logical CPUs minus 2,
# so the machine stays usable while the suite runs.
if [[ -n "${TEST_JOBS:-}" ]]; then
    if [[ ! "$TEST_JOBS" =~ ^[1-9][0-9]*$ ]]; then
        echo "test: TEST_JOBS must be a positive whole number, got '$TEST_JOBS'" >&2
        exit 1
    fi
    jobs="$TEST_JOBS"
else
    jobs=$(($(getconf _NPROCESSORS_ONLN) - 2))
    if ((jobs < 1)); then
        jobs=1
    fi
fi

# TIER=fast: the debug preset without the [slow] tests or pluginval, before
# every commit. TIER=full (default): everything, at the end of each block and
# in CI.
tier="${TIER:-full}"
if [[ "$tier" != "fast" && "$tier" != "full" ]]; then
    echo "test: TIER must be fast or full, got '$tier'" >&2
    exit 1
fi

if [[ "$tier" == "fast" ]]; then
    run_preset "${PRESET:-debug}"
elif [[ -n "${PRESET:-}" ]]; then
    run_preset "$PRESET"
else
    run_preset debug
    run_preset rtsan
fi
