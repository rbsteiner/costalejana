#!/usr/bin/env bash
# Static checks for project code (src/, tests/, tools/): formatting with
# clang-format and static analysis with clang-tidy. Exits non-zero on any
# finding.
#
# Uses Homebrew LLVM by absolute path instead of the PATH, so Apple Clang stays
# the default compiler. Needs a configured debug preset for the compilation
# database (cmake --preset debug).
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$repo_root"

llvm_bin="${LLVM_BIN:-/opt/homebrew/opt/llvm/bin}"
build_dir="${BUILD_DIR:-build/debug}"

if [[ ! -x "$llvm_bin/clang-tidy" || ! -x "$llvm_bin/clang-format" ]]; then
    echo "lint: clang-tidy or clang-format not found in $llvm_bin (brew install llvm)" >&2
    exit 1
fi

# Catch a broken .clang-tidy (unknown check names, bad YAML) even when there
# are no sources to lint yet.
"$llvm_bin/clang-tidy" --verify-config >/dev/null

# Tracked and new files, never ignored ones (build/ and fetched dependencies).
# A while loop instead of mapfile: macOS ships bash 3.2.
sources=()
while IFS= read -r file; do
    sources+=("$file")
done < <(git ls-files --cached --others --exclude-standard -- \
    'src/*.cpp' 'src/*.h' 'tests/*.cpp' 'tests/*.h' 'tools/*.cpp' 'tools/*.h')

if [[ ${#sources[@]} -eq 0 ]]; then
    echo "lint: no project sources yet, nothing to check"
    exit 0
fi

# Checked only once there are sources: CMake writes no compilation database
# for a project without compiled targets.
if [[ ! -f "$build_dir/compile_commands.json" ]]; then
    echo "lint: $build_dir/compile_commands.json missing (cmake --preset debug)" >&2
    exit 1
fi

translation_units=()
for file in "${sources[@]}"; do
    if [[ "$file" == *.cpp ]]; then
        translation_units+=("$file")
    fi
done

echo "lint: clang-format on ${#sources[@]} files"
"$llvm_bin/clang-format" --dry-run --Werror "${sources[@]}"

# Headers are checked through the translation units that include them
# (HeaderFilterRegex in .clang-tidy). One clang-tidy per file, as many at a
# time as there are cores: on one core it took over a minute, too slow for
# the pre-commit hook. xargs exits non-zero if any file fails. Findings of
# files checked at the same time may interleave in the output.
if [[ ${#translation_units[@]} -gt 0 ]]; then
    echo "lint: clang-tidy on ${#translation_units[@]} translation units"
    printf '%s\0' "${translation_units[@]}" |
        xargs -0 -P "$(getconf _NPROCESSORS_ONLN)" -n 1 \
            "$llvm_bin/clang-tidy" -p "$build_dir" --quiet
fi

echo "lint: OK"
