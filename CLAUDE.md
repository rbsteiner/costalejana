# CLAUDE.md

Rules for AI coding agents working in this repository.

## Project

Costalejana is a shimmer reverb audio plugin (VST3, macOS) built with JUCE in C++.

Source of truth, in this order:
1. `docs/PRODUCT.md`: product intent.
2. `docs/SPEC.md`: architecture, parameters, acceptance criteria, test strategy, slice plan (section 4.9).
3. `docs/adr/`: technical decisions and their rationale.
4. `docs/PROCESS.md`: past mistakes and the rules they produced.

## Principles

1. **Ask, do not infer.** If something is ambiguous, missing or contradictory, stop and ask. Never invent requirements, APIs, values or behaviour. Never present a guess as a fact.
2. **KISS.** The simplest solution that meets the spec. No speculative abstractions, no features not in the current slice.
3. **Code is written for humans.** Clear names, small functions, comments that explain *why*, not *what*. If a reviewer needs the author to explain it, rewrite it.
4. **Commits are reviewable one by one.** Each commit does one thing, builds, passes tests and has a message that explains what and why. A reviewer must be able to follow the history commit by commit.
5. **Do not fool the tests.** Never weaken, skip, delete or special-case a test to make it pass. Never loosen a threshold. Never write code that detects test conditions. If a test seems wrong, stop and explain with evidence.
6. **Docs are decisions.** Never edit `PRODUCT.md`, `SPEC.md` or ADRs on your own. Propose the exact change and the reason.
7. **Rules with a cost state a budget.** Rules with a cost (time, tokens, CPU) state a budget. When a rule exceeds its budget, stop and report with measurements instead of following it silently.

## Workflow

1. **One slice per session.** Work only on the slice requested (SPEC 4.9).
2. **Plan first.** Present the plan (files, approach, criteria covered, open questions) and wait for approval before writing code. As soon as a slice plan is approved, commit it to the repo (the slice's "plan" section in `docs/PROCESS.md`). A plan never lives only in the conversation or in memory.
3. **Implement in small commits.** Conventional commit messages: `feat:`, `fix:`, `test:`, `docs:`, `build:`, `refactor:`, `ci:`. Before every commit, run the fast tier: `scripts/lint.sh` and `TIER=fast scripts/test.sh` (debug build, every test not tagged `[slow]`). Budget: 3 minutes. Run the full suite (`scripts/test.sh`: every test, debug and rtsan, pluginval) at the end of each block, before every push, and in CI. Budget: 15 minutes. In CI each preset runs in its own job; budget: 20 minutes per job (measured: debug 15.2, rtsan 12.3, release 5.4). The 30-minute timeout is the hard limit, never the fix. Report each result in one line. A tier over its budget is a stop: report the measurements (Principle 7). Never commit on a known failure. Never bypass the pre-commit hook (`--no-verify`).
4. **Review before declaring done.** Once per slice, run the `code-reviewer` and `security-reviewer` subagents (`.claude/agents/`) on the slice diff. Fix or explicitly report every finding. Run `security-reviewer` before committing a change that modifies `.github/`; adds or changes a script in `scripts/`; adds, removes or updates a dependency or anything downloaded; changes compiler or linker flags or injects libraries; or writes or installs anything outside the repository. Adding or removing project source files in existing CMake lists does not require it. Everything else is reviewed at slice close.
5. **Close the slice.** Run the full test suite, report results against the slice's acceptance criteria, list what must be checked by ear, and draft a `docs/PROCESS.md` entry for any significant mistake.
6. **End the session.** Before ending a session, list every decision, plan item and pending question from the session, and for each one point to the file and section in the repo where it lives. Anything that isn't in the repo gets committed before the session ends. Never answer 'nothing will be lost' without that list.
7. **One block per session.** A session covers one block of commits at most. When a block is done, run the end-of-session list, tell the author to start a new session, and do not start the next block in the same session, even if asked. Review fixes go in their own session.
8. **Mirror messages to a file.** Whenever you stop for a decision or finish a step, also write your full message to build/notes/latest.md, overwriting it. build/ is ignored by git.

## Technical rules

### Toolchain and style
- JUCE is pinned to a tagged release. Check the pinned version's headers instead of relying on memory.
- CMake only. No Projucer, no `.jucer` files.
- C++20. RAII, `std::unique_ptr` for ownership, standard containers, `constexpr`, `[[nodiscard]]`, `noexcept` on the audio path.
- No owning raw pointers. No `new`/`delete` in project code.
  - Exception: JUCE factory functions that return owning raw pointers (`createPluginFilter`, `createEditor`), marked with NOLINT and a comment.
  - Exception: the global `operator new`/`operator delete` replacements in `tests/rt/AllocationCounter.cpp` (test binary only), which must call `malloc`/`free`. Each NOLINT names the exact check and says why. One `NOLINTBEGIN`/`NOLINTEND` block there covers `readability-inconsistent-declaration-parameter-name`, because the standard library declares these operators with reserved parameter names.
- No deprecated APIs. Warnings, including deprecation warnings, are errors.
- If `-Wconversion` or narrowing warnings start to need many `static_cast`s to silence them, stop and tell the author instead of adding more.
- `clang-tidy` and the formatter must pass. No `NOLINT` without approval.
- No new dependencies (libraries, submodules, tools, GitHub Actions) without approval.

### Real-time safety (audio thread)
Inside `processBlock` and everything it calls:
- No allocation, no locks, no waiting, no system calls, no I/O, no logging, no exceptions.
- Cross-thread communication through atomics or lock-free structures only.
- All buffers allocated in `prepareToPlay`, sized for its sample rate and the longest delays and modulation.
- Times in milliseconds or seconds, converted with the current sample rate. No hardcoded sample counts.

### Code structure
- `src/dsp/`: DSP components in plain C++, no JUCE dependency where possible, unit-testable in isolation.
- `src/plugin/`: JUCE processor, parameters, editor, state.
- `tests/unit/`, `tests/render/`: tests.
- `tests/unit/plugin/`: tests of the JUCE processor, parameters and state (not isolated DSP, not renders).
- `tests/unit/render/`: unit tests of the render tooling (metrics, click detector, renderer).
- `tests/fixtures/`: input audio. Do not modify.
- `tests/reference/`: approved reference metrics. Do not modify.
- `tools/render/`: offline render harness.

### Parameters
- Parameter IDs (SPEC 2.2) are a public contract. Never rename or remove them.
- Macro curves live only in `MacroCurves` as data tables (SPEC 2.4).
- DEV parameters exist only with `COSTALEJANA_DEV_MODE=ON` (SPEC 2.5).

### Security
- Never commit secrets, tokens, certificates, signing identities or personal paths. Keep `.gitignore` current.
- Treat plugin state (`setStateInformation`) as untrusted input: validate size, structure, types and ranges; unknown or invalid data falls back to defaults without crashing.
- File writing (dev snapshots) only to the documented folder, with sanitised file names, never on the audio thread.
- Dependencies pinned to exact versions (JUCE by tag, CMake `FetchContent` by tag or hash).
- GitHub Actions: pin third-party actions by commit SHA, set minimal `permissions`, never echo secrets.

## Context and cost

- **Never read or search the JUCE source tree, `build/` or other third-party code in bulk.** Open a specific JUCE header only to confirm a specific API.
- Read only the files and sections needed for the current task. Do not re-read files already in context.
- Test and build scripts print **summaries**: failures with their relevant lines, not full logs. When running commands, filter output (`tail`, `grep`) instead of reading thousands of lines.
- Use subagents only when they save context (isolated searches, reviews), not by default. Reviewers run **once per slice**, on the slice diff only, plus `security-reviewer` before the commits listed in Workflow, point 4.
- Keep this file short. Detail belongs in `docs/`.

## Testing rules
- Run the relevant tests after every change and the full suite before closing a slice.
- A test that takes more than 20 s in the debug preset is tagged `[slow]`. A `[slow]` test still runs in the full suite; the tag never hides a failure.
- Never run `scripts/approve.sh` or modify `tests/reference/` unless explicitly asked in the current session. Approving sound is a human decision.
- Tests check safety and behaviour. They never claim that something "sounds good".

## Commands

Filled in during slice 0:

- Configure and build: `cmake --preset debug && cmake --build --preset debug`
- Enable the versioned git hooks once per clone: `git config core.hooksPath .githooks`
- Run all tests: `scripts/test.sh`
- Fast test tier: `TIER=fast scripts/test.sh` (before every commit).
  - Parallel test jobs: `TEST_JOBS=<n> scripts/test.sh` (default: logical CPUs minus 2, at least 1, so the Mac stays usable).
- Run pluginval: `scripts/pluginval.sh [preset]` (default `debug`; build the preset first)
- Prove tests by mutation: `scripts/mutate.py MUTATIONS_JSON TEST_SPEC [--preset NAME]` (mutated files must be committed first; see the script header)
- Render a scenario: not available yet. The `costalejana-render` executable is deferred (PROCESS.md, slice 1 plan decisions); render tests use the render library through `scripts/test.sh`.
