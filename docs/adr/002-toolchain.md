# ADR-002: Build toolchain

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decider:** Reimon (author)

## Context

ADR-001 chose JUCE with CMake, C++20 and warnings as errors. The walking skeleton slice had to turn that into a concrete build: generator, optimisation settings, warning flags and the plugin validator. These decisions were approved during slice 0.

## Decisions

### Ninja as the CMake generator

Fast incremental builds, and the same generator locally and in CI.

### No link-time optimisation (LTO) in v1

KISS: LTO makes linking slower, complicates the build, and no measured CPU problem justifies it. JUCE's `juce_recommended_lto_flags` is not linked.

Revisit if P1 (CPU) fails.

### Warning policy

- The plugin target links `juce::juce_recommended_warning_flags` (includes `-Wconversion`, `-Wshadow-all`, `-Wdeprecated`) and sets `COMPILE_WARNING_AS_ERROR`.
- JUCE module sources compile inside the plugin target, so the flags apply to them too. JUCE 9.0.7 builds clean with them in Debug and Release, so the flags are not limited to project sources.
- `-Wconversion` and narrowing warnings can tempt the agent to silence them with `static_cast`. If casts start to pile up, the agent stops and tells the author (rule in `CLAUDE.md`).

**Known gap:** JUCE builds the VST3 wrapper (`juce_audio_plugin_client_VST3.mm`) in an internal sub-target, `Costalejana_VST3`. It receives the warning flags but not warnings-as-errors, because that property is not inherited from the plugin target. It is left this way because the wrapper contains no project code and builds without warnings today; forcing the property onto JUCE's internal targets would couple the build to JUCE internals. A warning there would still show in the build output and count against DoD 4.8.3.

### pluginval v1.0.4

Used as a prebuilt binary, pinned to v1.0.4 and verified by SHA-256 before running. The hash is recorded where pluginval is integrated into the build or test scripts.

### Catch2 3.16.1

Unit test framework (SPEC 4.1). Fetched with CMake `FetchContent` like JUCE: pinned to the commit of tag `v3.16.1` and the SHA-256 of its archive.

Built with `CATCH_CONFIG_NO_COUNTER`, so test names are made unique with `__LINE__` instead of `__COUNTER__`. Newer Clang flags `__COUNTER__` as a C2y extension under `-Wpedantic`, which would fail the test build with warnings as errors once Apple Clang catches up. The only cost is that two test cases cannot share a line, which clang-format already prevents.

### CMake presets

`debug`, `release`, `live` and `rtsan` (SPEC 4.5, 4.6). Only `live` (RelWithDebInfo) copies the VST3 to the user's plugin folder, through `COSTALEJANA_COPY_PLUGIN` (off by default), so debug, release and CI builds never overwrite the plugin installed for Live.

The `rtsan` preset compiles every C++ target against the macOS SDK's libc++ headers (`-nostdinc++` plus the SDK's `usr/include/c++/v1`), because Homebrew Clang otherwise pairs its own, newer libc++ headers with the older system libc++ it links. Binaries link only the system libc++ and the RealtimeSanitizer runtime.

## Consequences

- Every build on every preset fails on any new warning in project code or JUCE module sources.
- Bumping JUCE may surface new warnings that fail the build; they are fixed or reported, never silenced by relaxing flags.
- The author installs the plugin for Live by building the `live` preset; no other build touches the plugin folder.
