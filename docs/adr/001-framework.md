# ADR-001: Plugin framework

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decider:** Reimon (author)

## Context

Costalejana is a personal shimmer reverb plugin (see `docs/PRODUCT.md`): VST3, macOS only, used in Ableton Live 12, with a minimal interface in v1.

The code will be written mostly by an AI coding agent. The author is a senior developer but has no C++ or Rust experience. His role is to define the product, set the technical direction, review and verify. The agent writes the code.

This shifts the main selection criterion. The question is not "which language does the author know", but **"in which ecosystem does the agent produce reliable, idiomatic code, and how do we stop it from producing outdated code"**.

## Options considered

### Option A: JUCE (C++)

- Industry standard for audio plugins, mature, VST3 on macOS well proven in Live.
- `GenericAudioProcessorEditor` gives a usable interface with zero design work.
- Parameters exposed through `AudioProcessorValueTreeState` are automatable and MIDI mappable from the host.
- Most DSP reference material (books, papers, forums) is in C/C++.
- A very large amount of public JUCE code exists, so the agent is comfortable with it.
- Licensing (JUCE 9): dual licence, AGPLv3 or the commercial JUCE 9 EULA. Two options for Costalejana:
  - **AGPLv3**: Costalejana is licensed under AGPLv3, and anyone who receives the plugin must be able to get its source under the same terms. No EULA to accept.
  - **JUCE 9 EULA**: no obligation to share the source; the EULA terms must be accepted and checked against the intended use.
- Neither option dictates repository visibility: under AGPLv3, source obligations apply only when the plugin is distributed to others, or when a modified version is offered for use over a network (AGPLv3 section 13, not applicable to a local plugin).
- Decision (2026-12-13): **AGPLv3** (`LICENSE`). The repository is a public portfolio, the plugin is for personal use and no binaries are distributed. If it is ever distributed, its source is already public under AGPLv3.

### Option B: nice-plug (Rust)

- Clean, modern API; VST3 and CLAP.
- Testing DSP with `cargo test` is more convenient out of the box.
- Built-in detection of memory allocations on the audio thread in debug builds.
- Younger ecosystem: community fork of NIH-plug, which is in maintenance mode. Less public code, fewer answers when host integration fails.

## Decision

**JUCE (C++).**

In the author's words: easier testing in Rust is tempting, but without knowing C++ (or Rust) the project needs an ecosystem where the agent is comfortable and reliable. A less mature system cannot offer that.

## Consequences

### Positive

- The agent works in its strongest audio ecosystem.
- Plenty of reference material for DSP and for JUCE itself.
- Fast path to a working plugin in Live (walking skeleton).

### Negative and risks

1. **Legacy bias of the agent.** A mature ecosystem carries many layers of history, and agents tend to reproduce what is most frequent rather than what is current. The author has seen this in PHP: docblocks instead of native type declarations, because old codebases dominate the training data. In JUCE the equivalent risks are: Projucer-based project setup instead of CMake, raw `new`/`delete` and owning raw pointers, deprecated JUCE classes and APIs, pre-C++17 idioms copied from old tutorials and forum posts.
2. **No automatic real-time safety net.** Nothing in C++ or JUCE prevents an allocation, a lock or I/O on the audio thread.
3. **The author cannot review C++ in depth.** Review must rely on tests, tooling and architectural reading rather than line-by-line expertise.

### Mitigations

For risk 1 (legacy bias), make "modern" enforceable instead of hoped for:

- Pin a specific, recent stable JUCE release by tag (git submodule or CMake `FetchContent`). The agent works against that version only.
- **CMake only.** No Projucer, no `.jucer` file.
- **C++20** as the language standard.
- Compiler warnings treated as errors, including deprecation warnings, so deprecated JUCE APIs fail the build.
- `clang-tidy` with `modernize-*`, `cppcoreguidelines-owning-memory` and related checks run in the build or CI. This plays the role that PHPStan and Rector play in PHP.
- `CLAUDE.md` states the rules explicitly (no owning raw pointers, no Projucer, prefer current JUCE APIs, check the pinned JUCE version's headers instead of assuming from memory).

For risk 2 (real-time safety):

- `CLAUDE.md` states the audio thread rules: no allocation, no locks, no I/O, no exceptions inside `processBlock`.
- Offline test harness that renders audio through the processor and checks for NaN, Inf, runaway levels and denormal CPU spikes.
- Evaluate Clang's RealtimeSanitizer (`-fsanitize=realtime`, LLVM 20+) in a debug build. Check whether Apple Clang supports it or whether Homebrew LLVM is needed. Decision deferred to SPEC.md.
- pluginval run at a high strictness level.

For risk 3 (limited review):

- Acceptance criteria in SPEC.md are measurable and covered by tests, so correctness does not depend on reading the code.
- The author reviews diffs at the architecture level (what changed, where, why) and asks the agent to explain any non-obvious C++.
- Sound quality is verified by ear against reference renders approved by the author.

## Revisit if

- The agent repeatedly produces code that fails the modernisation tooling and the friction outweighs the benefit.
- nice-plug (or another Rust framework) reaches clear maturity and the author wants to learn Rust as a goal in itself.

## Revisions

- 2026-12-08: licensing note corrected for JUCE 9 (decision pending).
- 2026-12-13: licensing decided: AGPLv3.
