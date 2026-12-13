#!/usr/bin/env bash
# Runs pluginval at strictness level 8 on a built preset's VST3 (H1, SPEC 4.4).
# Usage: scripts/pluginval.sh [preset]  (default: debug; build the preset first)
#
# The random seed is fixed so every run is reproducible; PLUGINVAL_SEED
# overrides it. Prints a summary; the full output goes to the preset's logs.
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$repo_root"

preset="${1:-debug}"
seed="${PLUGINVAL_SEED:-20261213}"
strictness=8

# Pinned prebuilt release (ADR-002), verified before every run.
version="1.0.4"
archive_url="https://github.com/Tracktion/pluginval/releases/download/v$version/pluginval_macOS.zip"
archive_sha256="3c4c533bda0c5059eea3ddaea752d757ee2025041f0f47e6bcb0e87f6082b29f"
tool_dir="build/tools/pluginval-$version"
archive="$tool_dir/pluginval_macOS.zip"

log_dir="build/$preset/logs"
log_file="$log_dir/pluginval.log"
mkdir -p "$tool_dir" "$log_dir"

# Same as in test.sh: sed reads its whole input, so grep never gets SIGPIPE.
print_matches() {
    local max_lines="$1"
    shift
    { grep "$@" || true; } | sed -n "1,${max_lines}p" >&2
}

if [[ ! -f "$archive" ]]; then
    curl --proto '=https' --proto-redir '=https' -sSfL -o "$archive.part" "$archive_url"
    mv "$archive.part" "$archive"
fi
actual_sha256="$(shasum -a 256 "$archive" | cut -d ' ' -f 1)"
if [[ "$actual_sha256" != "$archive_sha256" ]]; then
    echo "pluginval: SHA-256 mismatch for $archive (got $actual_sha256); deleted it" >&2
    rm -f "$archive"
    exit 1
fi

# Extract the verified archive afresh, so the binary that runs is the one
# that was checked.
rm -rf "$tool_dir/app"
unzip -q "$archive" -d "$tool_dir/app"
pluginval="$tool_dir/app/pluginval.app/Contents/MacOS/pluginval"

plugins=("build/$preset"/Costalejana_artefacts/*/VST3/Costalejana.vst3)
if [[ ${#plugins[@]} -ne 1 || ! -d "${plugins[0]}" ]]; then
    echo "pluginval: no single built VST3 in build/$preset; build the preset first" >&2
    exit 1
fi
plugin="${plugins[0]}"

# pluginval loads the plugin with dlopen, too late for RealtimeSanitizer to
# set itself up, so its runtime is injected into pluginval at launch.
preload=""
if [[ "$preset" == "rtsan" ]]; then
    resource_dir="$(/opt/homebrew/opt/llvm/bin/clang++ -print-resource-dir)"
    preload="$resource_dir/lib/darwin/libclang_rt.rtsan_osx_dynamic.dylib"
fi

if ! env ${preload:+"DYLD_INSERT_LIBRARIES=$preload"} "$pluginval" \
    --strictness-level "$strictness" --random-seed "$seed" --validate "$plugin" \
    >"$log_file" 2>&1; then
    echo "pluginval [$preset]: failed at strictness $strictness, seed $seed (full log: $log_file)" >&2
    echo "  reproduce: PLUGINVAL_SEED=$seed scripts/pluginval.sh $preset" >&2
    print_matches 40 -E "FAILED|!!!|ERROR: RealtimeSanitizer|unsafe function" -A3 "$log_file"
    exit 1
fi

echo "pluginval [$preset]: passed at strictness $strictness, seed $seed"
