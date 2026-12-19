# PROCESS

## Slice 0: walking skeleton (running notes)

### Spec issues found by the agent during planning
- SPEC 4.9 placed user parameters in slice 6, while H2 and H3 (slice 0) require them. Fixed: parameters declared in slice 0 without DSP effect.
- SPEC 1.2 said the dry path keeps the original channel layout, which is impossible with mono in / stereo out. Fixed: mono is copied to both channels at unity gain.
- ADR-001 claimed "free tier covers personal use"; JUCE 9 is dual licensed (AGPLv3 or EULA). Fixed: both options documented, decision pending before first push.

### Agent mistakes
- SPEC 1.2: the agent resolved a contradiction by adding a line instead of rewriting the contradicting one. Detected by the author in diff review. Lesson: when fixing a contradiction, check that the old statement is gone, not just that the new one is there.
- lint.sh failed on a project without compiled targets (no compilation database yet). The agent reported it as "a limitation until commit 3" instead of a bug. Detected when the author asked to confirm the build and lint passed on commits 1 and 2. Lesson: every commit must pass every check that exists at that commit; a known failure is a bug, not a limitation.
- During the state-validation mutation checks, two mutations did not compile under `-Werror`, and the script reported the previous binary's test results as if they were the mutation's. Detected by the agent before reporting; redone with mutations that compile. Lesson: a mutation run must check that the build succeeded before reading test results.
- `maxAbsoluteDifference` used `std::max`, which silently drops NaN, so B11 would have accepted NaN output. Self-detected before use; NaN now counts as infinite difference, confirmed by the NaN mutation. Lesson: any metric that compares or aggregates floats must handle NaN explicitly.
- The agent tried to commit with a Claude `Co-Authored-By` line, against the author's rule. The commit was blocked by the permission check and redone without the line; no commit carries it. Lesson: the author's rules override the tool's default commit attribution.
- The CI workflow (`cd40f51`) was committed and pushed without a security review; the author required one before the commit. Detected by the author after the push. Reviewed afterwards: the author's four constraints passed and there were no critical or high findings; the medium finding (unpinned `brew install llvm`) was accepted as a risk. Lesson: changes to `.github/`, `scripts/` or CMake files get `security-reviewer` before their commit (rule added to `CLAUDE.md`).

### Agent improvements over the author's proposals
- Kept `cppcoreguidelines-pro-bounds-pointer-arithmetic` against the author's suggestion, proposing `std::span` in `src/dsp/` so pointer arithmetic lives only at the JUCE boundary. Accepted: better design and easier testing.
- Corrected its own ADR licensing text before presenting it (AGPL obligations apply to recipients, not "must publish").
- Corrected the author's proposed licensing sentence with AGPLv3 section 13 (network use), noting it does not apply to a local plugin.
- Verified the B1 mono test by mutation: removed the mono-to-stereo copy, confirmed the test failed, restored the code.
- Homebrew's install caveat about libc++/libunwind, passed on by the author, led the agent to find a real mismatch in the rtsan build (libc++ 23 headers against the older system libc++). Resolved by compiling against the SDK's libc++ headers; verified with otool.

### Constraints discovered
- Apple Clang 17 does not support RealtimeSanitizer; Homebrew LLVM 23 does. Used only for the rtsan preset and lint tools.
- JUCE requires owning raw pointers in `createPluginFilter` and `createEditor`. Documented as the only exception to the no-`new` rule, with NOLINT and a comment.
- Live keeps a plugin binary loaded until it quits. After installing a new build with the `live` preset, restart Live before checking anything.
- DoD 4.8.1 (tests pass in CI) waited for the first push, which waited for the license decision (AGPLv3, ADR-001, 2026-12-13). Both done on 2026-12-13; CI is green on `main` since run 49158658517.
- `scripts/test.sh` always runs the `rtsan` preset, which needs Homebrew LLVM. CI installs it on every run without a cache: it took 47 s in run 49158658517, and standard runner minutes are free on the public repository.
- CI installs Homebrew LLVM with an unpinned `brew install llvm`: Homebrew has no `llvm@23` while 23 is the current major (checked 2026-12-13). Accepted risk (author, 2026-12-13, security review finding 1): the job holds no secrets and a read-only token, and CI fails with a clear message if the major drifts from 23. Move to an LLVM release tarball pinned by SHA-256 only if a patch release ever breaks the build.
- GitHub repository settings (author, 2026-12-13): workflow runs from all external contributors need approval, only GitHub-created actions are allowed, and actions must be pinned to a full-length commit SHA.
- pluginval at strictness level 8 does not detect a `setStateInformation` that ignores its data: with that mutation it still reported SUCCESS. State restoration is covered by P2 and the state tests, not by H1.
- RealtimeSanitizer does not work when pluginval loads the plugin with `dlopen` ("Interceptors are not working"). `scripts/pluginval.sh` injects the RTSan runtime with `DYLD_INSERT_LIBRARIES`, which works because pluginval has the `disable-library-validation` entitlement; verified with a `std::mutex` mutation. If a future pluginval drops the entitlement, the rtsan run aborts visibly.

### Tools added
- clangd-lsp plugin (Claude Code) with Apple clangd 17, matching Apple Clang. `.clangd` points it at `build/debug/compile_commands.json` (clangd does not search `build/<preset>/`). clangd also runs clang-tidy from `.clang-tidy` with Apple's older check set, so the editor may show fewer findings than `scripts/lint.sh`, which remains the official lint.
- From the Claude Code LSP tool, hover on JUCE symbols works but "go to definition" on them returns nothing; it works on project symbols. Cause not confirmed (JUCE lives under the git-ignored `build/`). Hover is enough to confirm JUCE APIs.

### Manual checks so far
- H3 (2026-12-08, author, in Live 12): the six parameters appear in the plugin window and in the track's automation chooser, with defaults as in SPEC 2.2 and percentages shown as "60 %". MIDI Map mode highlights the device, but no mapping was tried (no MIDI controller at hand).
- H3 MIDI mapping and H2 (2026-12-13, author, in Live 12, build `70c5537` installed with the `live` preset after restarting Live): Freeze mapped in MIDI Map mode to a note from the computer MIDI keyboard (no hardware controller needed) and toggled by it; a set saved with all six parameters away from their defaults reopened after quitting Live with the same values. Both passed.

### Pending
- Check with a temporary build failure that `scripts/test.sh` stops with an error and never runs the tests of a previous binary; if not, fix it in a `fix:` commit. Done 2026-12-13: with a `static_assert(false)` appended to `PluginProcessor.cpp`, the script printed "build failed", exited 1, and `ctest.log` kept its previous modification time. No fix needed.
- `rtsan` preset: use the macOS libc++ and libunwind, not Homebrew's, unless there is a concrete reason with evidence. Done 2026-12-13: Homebrew Clang by default compiled against its own libc++ 23 headers but linked the system libc++, a mismatch. Every C++ target now uses the SDK's libc++ headers; `otool -L` shows the test binary and the plugin link only `/usr/lib/libc++.1.dylib` and the RTSan runtime from Homebrew, and no libunwind of their own.
- `scripts/test.sh` always runs `rtsan`; the CI runner will have to install and cache LLVM. Done 2026-12-13: CI installs it on every run and fails if the major is not 23; no cache, since the install takes 47 s (run 49158658517).
- CI (DoD 4.8.1): the GitHub Actions workflow was never written (there is no `.github/`), so the first push runs no CI. First task of the next session: plan and write the workflow on a macOS runner. Done 2026-12-13: `.github/workflows/ci.yml` (`cd40f51`) runs on `macos-15` (arm64) with Xcode 26.3: debug, lint, rtsan and release, each with unit and render tests and pluginval. Run 49158658517 was green on `main` in 13 min 43 s. DoD 4.8.1 met.
- CI: run pluginval with a different random seed on each run, always printed, so the exploratory part is not lost. Local runs keep the fixed seed. Done 2026-12-13: the fixed seed stays the gate on every preset; one extra run on debug uses a random seed, printed in the log and the step summary, and a failure blocks the build. Passed in run 49158658517.
- State format version: the saved state has no version or format marker. Add one in the first slice that adds, renames or reinterprets a parameter (slice 0 code review, finding C5).
- Deeply nested XML in the plugin state: a temporary test with 21,000 nested tags in 63 KB (under the 64 KiB cap) did not crash in debug or release with JUCE 9.0.7 (2026-12-13, slice 0 security review). Repeat the experiment whenever JUCE is updated.
- Exact step comparison in `src/plugin/State.cpp` (`exactlyEqual` on the step count): correct while every stepped parameter has integer steps, but a continuous parameter with a fractional interval (0.1, 0.01) would reset its own saved values to default. Revisit when such a parameter is added (slice 0 reviews, findings S2 and C6).
- Steinberg's VST3 validator: pluginval skips it ("validator path hasn't been set") because it needs a separate binary. Adding it is a new dependency and needs approval.

### Process notes (author side)
- Copying long agent output from the terminal lost lines. For reviews that matter, have the agent write the output to a file.
- Decisions approved in conversation were not written to the repo and were lost when the session restarted. Rule: every decision is recorded in code or docs before the session ends.

### Usage
- Not measured yet. Slice 0 spans more than one session (the author restarted Claude Code to activate clangd), so close-slice must add up every session of this project since the slice started, not only the last one.

## Slice 0: Walking skeleton

- Date: 2026-12-13
- Commits: 05f109f..the commit that adds this entry (42 commits, including it)
- Usage: 44,074,317 tokens, $23.06 (ccusage 20.1.2, 3 sessions: eb26f23b, 1fbb9ebc, eaec6387; eb26f23b also includes the close-slice skill commit, which predates the slice). Subagent usage: unknown whether ccusage includes it. /usage: not taken.
- Biggest context consumers: the long session eaec6387 (34.4 M tokens, one context compaction): mutation runs, repeated builds and two reviewer subagents. 33.3 M of its 34.4 M tokens are cache reads: the cost is driven by session length, not by the work. For slice 1: shorter sessions, one per block of commits, with every decision in the repo.
- Acceptance criteria: 10 pass (B1, B8, B9 layouts only, B11, P2, H1, H2, S1, S7 automated; H3 by the author's check in Live 12), 0 manual, 0 pending. DoD 4.8.1 (tests pass in CI) pending: no remote until the license decision (ADR-001).
- Spec issues found: SPEC 4.9 put user parameters in slice 6 while H2/H3 need them in slice 0; SPEC 1.2 kept the original channel layout, impossible with mono in / stereo out; ADR-001 misstated the JUCE 9 license. All fixed in slice 0.
- Agent mistakes: a SPEC contradiction fixed by adding a line without removing the old one (author, diff review); lint.sh failed with no sources and was called a limitation (author); mutation runs read a previous binary's results after a failed build (agent); maxAbsoluteDifference dropped NaN through std::max (agent); a commit attempted with a Claude Co-Authored-By line (permission check).
- Changes made because of them: every commit passes every existing check; mutation runs check the build before reading results; float metrics handle NaN explicitly; every decision is recorded in code or docs before the session ends; test.sh stops on a build failure (verified by mutation).
- Review findings: 3 fixed (HTTPS-only download, B9 rejection test, B1 render test), 6 accepted (nested XML refuted by experiment, Homebrew paths, lenient percent text, per-block channel query, 1-channel buffer case, release-only assert), 4 deferred (CI, state format version, two notes on exact step comparison).

## Slice 1: delay line + feedback (running notes)

### Plan decisions (author, 2026-12-14)
- One fixed-length delay line with feedback, 97 ms (indicative): 100 ms would put 220 Hz, the B6 and S6 test tone, on a comb resonance peak. Space drives only the loop gain, through `int_decay` (the Space column of `MacroCurves`, brought forward from slice 6); it does not change the delay length (`int_size` belongs to the FDN), so a Space jump cannot glide the pitch.
- Mix takes effect (equal-power, SPEC 1.3). Shimmer, Tone, Interval and Freeze still have no effect; B6 passes trivially for Shimmer and Tone until slices 3 and 4 and cannot be proven by mutation before then.
- The wet signal is mono, copied to both channels (decorrelation is slice 2).
- Smoothing: 30 ms linear ramp on the loop gain and Mix, to be tuned by ear.
- `getTailLengthSeconds()` returns the current RT60 of Space.
- The soft limiter (S2) comes forward from slice 4. Before implementing it, the agent explains how S3 still detects a runaway the limiter would flatten.
- S3 short-term RMS window: 400 ms, longer than the delay. Input: 2 s of white noise, then 120 s of silence.
- S6 in slice 1 uses zero-mean inputs only (220 Hz sine over a whole number of cycles, silence); the full input set waits for the DC blocker (slice 4). White noise averages about 8e-4 over 10 s on its own, and the comb amplifies DC.
- S5: "silence" means a tail decaying into silence (impulse at Space 0). Timing alone may not fail without flush-to-zero on Apple Silicon (to be verified), so an extra deterministic test checks that the tail holds no subnormal values.
- Click detector: third difference as a cheap high-pass, RMS in 1 ms windows, a click when one exceeds the median of the surrounding 50 ms by more than 12 dB (indicative).
- B6 "within one block": the value changes between two blocks, as host automation does.
- Deferred: the `costalejana-render` executable (listening in Live is enough), interpolated delay reads (slice 2).
- SPEC text changes are sent to the author before they are committed.

### Slice 1 plan
- Block 1: done (pushed up to 383588c).
- Block 2: done (up to 5b5150f).
  - 4. Windowed RMS and mean in the render metrics, with NaN handled explicitly.
  - 5. Click detector (SPEC 4.3 as approved), with unit tests: no click on a faded-in sine or a slow amplitude ramp, a click on a step.
  - 6. Parameter changes over time in the renderer (needed for B6).
- Block 3: done (up to the commit that closes the slice). Every item below was implemented; the slice review added the fixes listed under the block 3 decisions.
- Block 3, one commit each:
  - feat: run a feedback delay in the wet path. Existing tests (B1, B8, B11, S1, S7) must stay green; B8 and B11 now exercise the loop because they use Mix 1. Includes: 97 ms delay, loop gain from int_decay (Space, through MacroCurves), equal-power Mix, 30 ms linear smoothing on loop gain and Mix, wet mono copied to both channels, and getTailLengthSeconds() returning the current RT60 of Space.
  - test: B6, each float parameter jumping 0→1→0 between two blocks, on a 220 Hz sine with fade-in. Mutations: remove Mix smoothing; remove loop gain smoothing. Shimmer and Tone pass trivially because they have no effect yet; say so at slice close.
  - Soft limiter on the wet output (S2), approved to come into this slice. Zero latency, so no lookahead: propose the design before implementing it. S3 must still detect a runaway as the agent explained: input noise peaking at -50 dBFS, a guard that fails the test as invalid if the reference level is not clearly below the ceiling, and the g = 1.0005 mutation with the limiter active.
  - test: S3 (basic). Mutation: g = 1.0005.
  - test: S6 (basic, zero-mean inputs). Mutation: add 1e-3 DC to the wet output.
  - test: S5, plus the deterministic check that the decaying tail contains no subnormal values. Mutation: remove ScopedNoDenormals.
  - docs: commands in CLAUDE.md, approved SPEC changes, PROCESS.md and reviewers.
- Block 3 decisions (author, 2026-12-15):
  - S6 input: the 220 Hz sine with a 50 ms raised-cosine fade-in (the B6 input), not a sine that starts abruptly. A simulated healthy comb fed the abrupt sine averages 1.7e-4 (Space 0) to 4.5e-3 (Space 1) over 10 s: its first half cycle carries DC, and the comb multiplies DC by 1/(1-g), about 90 at Space 1. With the fade-in it averages about 4e-5 at every Space anchor. The rest is the partial cycle cut off at the end of the render.
  - Wet limiter: memoryless soft clipper, zero latency. Identity below a knee at -6 dBFS (*indicative*); above it `sign(x) * (k + (c - k) * tanh((|x| - k) / (c - k)))` with ceiling c = -0.1 dBFS, continuous in value and slope at the knee, odd-symmetric (no DC), plus a final `min` against c for float rounding. Applied to the wet signal outside the loop, so a runaway still grows inside the loop. S3 guard: the test is invalid if its reference level is not at least 20 dB below the knee, or is below -100 dBFS (a silent loop would pass trivially).
  - The feedback loop lives in `src/dsp/FeedbackDelay`, with unit tests, and the processor gets tests of its own (echo position at 44.1, 48 and 96 kHz, tail length, Mix 0 leaves the dry signal untouched).
  - Smoothing (replaces the 30 ms linear ramp, author 2026-12-15): a 30 ms S-curve (raised-cosine) ramp on the loop gain and Mix. The corners of a linear ramp are slope jumps that the click detector sees on a 220 Hz sine: +34.8 dB over the median for a 0 to 1 gain ramp, +14.3 dB for the Space 0 to 1 loop gain change (threshold +12). The S-curve starts and ends with zero slope: +5.2 and +4.5 dB.
  - Smoothing, second change (author 2026-12-15, after the slice review): the S-curve restarted from zero slope at every new target, so under automation (a new target every block) the value barely moved: about 27 % of the way per 512-sample block, 0.5 % per 64-sample block (about 0.3 s of lag), and almost frozen at 1 sample. It is replaced by a cubic Hermite ramp over 30 ms that starts from the current value and current slope and ends on the target with zero slope; from rest it is the smoothstep 3p^2 - 2p^3. Simulated: B6 steps at +5.1 and +4.4 dB (threshold +12); a 1 s automation ramp tracked within 0.02 at blocks of 1, 32 and 512. Hermite can overshoot on a sharp reversal, so the loop gain is clamped to the curve's range and Mix to [0, 1]. A render test checks that automated Mix gives the same level (within 0.5 dB RMS) at 32 and 512-sample blocks.
  - Loop input: non-finite input samples become 0 before the loop, so one bad sample cannot poison the tail for good (safe by default).
  - `getTailLengthSeconds()` reports 2 x RT60 of Space (S4: the output falls below -100 dBFS within 2 x RT60), so a host bouncing the track does not cut an audible tail.
  - B6 runs with Mix = 1 when the jumping parameter is not Mix: the strictest case, since the dry signal cannot mask a click.

### Agent mistakes
- The slice 0 lesson "shorter sessions, one per block of commits" was recorded but not applied: session 48c1206c held block 3, both reviews, the review fixes, the slice close and the mutation script (37 M tokens, 36.4 M of them cache reads). Detected by the author from the usage figures. Fixed: CLAUDE.md Workflow 7 (one block per session; review fixes in their own session). Lesson: a lesson only counts once it is a rule the agent follows, not a note.
- Two mutation runs were read against tests that already failed on the original code: a render test that counted the dry NaN at Mix 1 (0 times NaN is NaN) and a unit test with an off-by-one echo index. Their "kills" were meaningless. Detected by the agent when a mutant that should have survived was reported killed. Fixed: the tests, and the mutation script now refuses to run unless the original builds and passes. Lesson: confirm the original passes before every mutation run; an empty `tail` is not a pass.
- A `docs:` commit (`e4d112e`) overwrote the start of the B6 plan bullet while inserting the review decisions, leaving a fragment. Detected by the agent while closing the slice; restored in the closing commit. Lesson: after an automated edit of a document, read the diff around the insertion point.
- The mutation script restored each file with `mv` from a copy made before the mutation, so the restored file was older than the mutant's object file and Ninja did not recompile it: the debug binary kept the last mutation. Detected by the agent when `scripts/test.sh` failed right after the mutation runs. The mutation results themselves were valid (each mutant was newer than its object). Fixed: the script touches the restored file and rebuilds. Lesson: restoring a file must leave the build in the original state, not just the source.
- At the end of the first slice 1 session, the author asked whether anything would be lost; the agent said no without checking. The block 3 plan lived only in the conversation and was lost. Lesson: end-of-session checks need evidence, not reassurance.
- The S-curve smoother was proposed after B6 failed with the linear ramp, checked only against single parameter jumps. Under automation it restarted from zero slope every block and lagged badly at small buffers. Detected by the slice code review. Fixed with a slope-preserving Hermite ramp and an automation test across block sizes. Lesson: a smoother must be checked under continuous automation and several block sizes, not only on a single step.
- The block 2 plan assumed Mix already had an effect and designed the renderer timing test around it, but the processor was still a pass-through. Detected when the test failed honestly (output bit-identical after the change). Fixed: the renderer takes the processor, and the test uses one that outputs its parameter value. Lesson: before designing a test that observes behaviour, check that the code under test already has that behaviour.

### Process notes (author side)
- Slice 0 recorded the "short sessions" lesson only as a note, so nothing enforced it, and slice 1's last session grew to 37 M tokens. Lessons that matter go into CLAUDE.md as rules.

### Constraints discovered
- clang-tidy (LLVM 23) flags every `container[i]` with `cppcoreguidelines-pro-bounds-avoid-unchecked-container-access`. Disabled for the same reason as `pro-bounds-constant-array-index`; libc++ hardening (fast mode) in the debug and rtsan presets traps out-of-range indexing instead. Verified by mutation: a one-past-the-end read trapped (SIGTRAP) in debug and read garbage silently in release.
- The macOS SDK ships libc++ 20.1 with hardening off by default. JUCE writes files from compile definitions, so the hardening definition cannot use a language generator expression.
- `-Wfloat-equal` forbids `==` on floats; exact comparisons in tests use Catch2's `WithinULP(expected, 0)`.
- The sandbox blocks writes to `.claude/agents/` and running processes under lldb.
- libc++ hardening on the CI runner (Xcode 26.3 SDK): run 49265315326 was green in 14 min 22 s versus 13 min 43 s before, no measurable cost.

### Pending
- Listening checks (author, in Live), slice 1: the 97 ms comb at several Space values; the 30 ms Hermite smoothing of Mix and Space, both on jumps and under automation; the wet limiter knee (below).
- B6 passes trivially for Shimmer and Tone, which have no effect yet; it cannot be proven by mutation for them until slices 3 and 4.
- The loop gain clamp and the Mix clamp after the smoother (fix `bc30f0f`) survive mutation: no test drives the smoother past its range. A test needs automation that reverses sharply near the ends of the range.
- The mutation script lives only in the session scratchpad. Proposal for the author: keep it in `scripts/` (needs approval and a security review, CLAUDE.md Workflow 4). Done 2026-12-15, approved by the author: `scripts/mutate.py`, after two security reviews (byte-exact atomic restores, signal handling, process-group kills on timeout or interruption, a path allowlist, committed-files-only so `git checkout` always recovers, argument validation).
- SPEC changes approved by the author (2026-12-14), to apply in a `docs:` commit at the start of the next session, before block 2. Done 2026-12-14. Exact texts:
  - 3.1, S3 row: `| S3 | No runaway: with Space and Shimmer at 1 and Freeze off, after 2 s of white noise peaking at -50 dBFS, the short-term RMS (400 ms windows) never rises more than 1 dB above its level 2 s after the input stopped, over 120 s. The low input level keeps a healthy loop below the wet limiter, so the limiter cannot hide a runaway. | Auto |`
  - 3.1, S5 row: `| S5 | Processing silence does not cost more than 1.5 x the time of processing a normal signal (no denormal CPU spikes). Silence is the tail of an impulse decaying into silence at Space 0; the normal signal is white noise. That tail also contains no subnormal values. | Auto |`
  - 4.3, click detector bullet, replaced by: `- Click detector: the third difference of the signal (a cheap high-pass) is measured as RMS in 1 ms windows; a window more than 12 dB (*indicative*) above the median of the surrounding 50 ms is a click.`
  - 4.9, slice 1 row: `| 1. Delay line + feedback | Basic loop with smoothing, soft limiter on the wet output | B6, S2, S3 (basic), S5, S6 (basic: zero-mean inputs only, until the DC blocker) |`
  - 4.9, slice 4 row: `| 4. Shimmer loop + loop chain | Shifter in the loop, HPF, Tone, saturation, DC blocker | S3 (full), S6 (full), B7 |`
- Slice 1 review findings not fixed, by decision (2026-12-15): an absurd sample rate in `prepareToPlay` (0, negative, NaN) gives wrong audio but no memory error, and SPEC 1.5 says nothing about it; `render::mean()` on an empty buffer returns NaN (tooling misuse only).
- Listening check (author): the wet limiter knee (-6 dBFS, indicative), in Live with loud material at high Space. A full-scale sine at Space 1 already peaks around 1.03 in the wet path, so the limiter will saturate audibly until auto gain (slice 7).
- `.claude/agents/security-reviewer.md`: the author updates the description to the new review rule (the sandbox blocks the agent from writing there). Done 2026-12-14 by the author.

## Slice 1: Delay line + feedback

- Date: 2026-12-15
- Commits: 319d0b0..the commit that adds this entry
- Usage: 47,624,456 tokens, $19.93 (ccusage 20.1.2, run by the author on 2026-12-15 at 10:19 UTC, shortly after the close commit; 2 sessions: 67b8b943 with 10,315,900 tokens and $5.85, 48c1206c with 37,308,556 tokens and $14.08). Attribution by last activity after the slice base commit 319d0b0: ccusage gives no start times, so 67b8b943 may also hold the docs commit 12a6374 made just before the base. 48c1206c holds 36.4 M cache-read tokens of its 37.3 M: as in slice 0, cost follows session length.
- Compared with slice 0 (44,074,317 tokens, $23.06 as recorded at its close): 8 % more tokens for 14 % less cost. Slice 0 is not recomputed: its session eaec6387 continued after that close (license, history rewrite, CI) and its current total of 47.2 M tokens and $21.58 includes that work.
- Acceptance criteria introduced (SPEC 4.9): B6, S2, S3 (basic), S5 and S6 (basic) pass, automated. Earlier ones stay green (B1, B8, B9 layouts, B11, P2, H1, H2, S1, S7). Manual: the listening checks under Pending.
- Spec issues found: S6 with an abrupt sine fails on a healthy comb (fixed by the faded-in input); the click detector needed an absolute floor; a linear parameter ramp clicks by the approved detector.
- Agent mistakes: see "Agent mistakes" in the running notes (mutation restore, lost block 3 plan, untested assumption about Mix, smoother checked only on single jumps, mutation runs on failing tests, an overwritten plan bullet).
- Changes made because of them: plans and decisions live in the repo as soon as approved; sessions end with a list pointing to where each decision lives; the mutation script restores with a rebuild and refuses to run on a failing original.
- Review findings (code and security reviewers, 2026-12-15): fixed: smoother lag under automation, NaN poisoning the loop, tail length, processBlock before prepareToPlay, fewer than two channels, non-positive RT60 in the table, the S5 timing caveat. Not fixed, by decision: absurd sample rates, `mean()` on an empty buffer.

## Slice 2: pre-diffusion + FDN tank (running notes)

### Plan decisions (author, 2026-12-18)
- Space now drives the FDN line lengths (`int_size`, 0.15 to 1). A 30 ms ramp on a length change would move the read position backwards (reversed audio, about -1.8x pitch) or forwards at almost four times the speed. `int_size` gets its own slow smoother (1 s, *indicative*). Corrected 2026-12-18: the agent first wrote that the read speed never strays more than about 10 % (about 1.5 semitones). Wrong: the Hermite ramp's steepest point moves size by 1.5 x 0.85 per second on a 0 to 1 jump, so the 300 ms line reads at about 0.62 of normal speed (about -8 semitones) and the 100 ms line at about 0.87 (about -2.4 semitones). A 4 s smoother would bring the worst case to about -2 semitones, with Space taking longer to settle. Kept at 1 s for now; the author decides 1 s versus 4 s by ear (Pending). Decay, diffusion and modulation depth keep the 30 ms Hermite ramp: Space is smoothed and the curves are evaluated per sample. The pitch glide while moving Space is an accepted "chosen aberration" and a listening check.
- Interpolated delay reads are linear: a weighted mean never amplifies, so the loop cannot run away through the interpolator (at Space 1 the gain per trip is about 0.99 and the saturation safety net arrives only in slice 4). It dulls the highs depending on the fractional delay; the ear decides whether that matters. Cubic was rejected for now: its gain was not proven to stay at or below 1.
- Line lengths: "mutually prime" cannot hold literally once lengths scale with Space and change with the sample rate. The intent is kept: 8 lengths in ms that are distinct primes in samples at 48 kHz and size 1, spread between about 100 and 300 ms (about 15 to 45 ms at size 0.15). Scaling keeps the ratios, which is what avoids common periodicities. Pre-diffusion delays are fixed (they do not scale with Space), a few ms, also primes in samples at 48 kHz. The agent sends the exact numbers and the SPEC 1.3 wording to the author before committing them.
- Test conditions the SPEC leaves open:
  - S4: 2 s of white noise peaking at 0 dBFS, Mix 1, Space 0, 0.5 and 1; the peak after `2 x RT60 + 1 s` from the end of the input is below -100 dBFS (about 121 s of render at Space 1).
  - B9 (decorrelation): white noise, Mix 1, the five Space anchors, mono and stereo input.
  - B10 (RT60): Space anchors 0 to 0.75 (Space 1 only has a lower bound in B2).
  - B2 and B10: an impulse low enough that the wet limiter does not act.
- Three processor tests become obsolete by design: the first echo at 97 ms, the gain per trip around the loop, and the wet reaching both channels identical (now they must differ, B9). They are replaced by equivalent processor tests in commit 7: wet present, tail following Space, left and right different.
- The `costalejana-render` executable stays deferred: listening in Live is enough for now.
- `FdnTank` design (approved 2026-12-18, block 2):
  - Sibling DSP components (`PreDiffuser`, `FdnTank`) get their delay times in samples from the caller. The processor owns the SPEC 1.3 constants in ms and converts them with the current sample rate, in one place. Tests can use short delays of their own (the pre-diffusion tests already use 23 to 61 samples). `FdnTank` also gets the sample rate, only because decay is set as RT60 in seconds (SPEC 2.3).
  - Per sample: `process(input, size, rt60Seconds)` returns left and right. Line lengths are `fullSizeLength_i * size`, fractional, read with linear interpolation.
  - Loop: read the 8 lines (`r_i`); the outputs come from `r_i`; feedback `f = Hadamard(g_i * r_i)`; each line is written `input / sqrt(8) + f_i`. `g_i = loopGainForDecay(length_i, rt60)`, recomputed every sample because size glides.
  - Outputs: left uses Hadamard row 1 (`+-+-+-+-`), right row 2 (`++--++--`), both divided by sqrt(8). They are orthogonal to each other and to the input vector (row 0): decorrelated taps. The wet level drops compared with slice 1 until auto gain arrives.
- Modulation design (approved 2026-12-18, block 2, commit 6):
  - `ModulationSource`: one stream of smoothed noise in [-1, 1]. Own xorshift32 generator: the standard distributions are implementation-defined (not deterministic across platforms) and clang-tidy rejects a constant-seeded `std::mt19937`. Every `1 / rate` seconds a new random target; a raised-cosine curve joins the previous target to the new one (zero slope at every joint). Starts at 0, so the lengths do not jump at start; `reset()` goes back to the seed. `prepare(sampleRate, rateHz, seed)`, `next()`. Largest change per sample: `pi * rate / sampleRate`.
  - `FdnTank` modulates the 4 odd lines (1, 3, 5, 7), each with its own fixed seed. Length: `fullSizeLength_i * size + depth * mod_i`; the depth does not scale with size (SPEC gives it in ms). `prepare(lengths, sampleRate, maxModulationSamples, modulationRateHz)`, `process(input, size, rt60, modulationDepthSamples)`; each line holds `ceil(length + maxModulation) + 1` samples, the processor passing 2 ms (top of the int_mod_depth range). The loop gain uses the modulated length, so the RT60 stays exact.
- Decay unit test measured below 500 Hz (author, 2026-12-18, option A). With modulation at size 1 the full band fell -33.1 dB over half an RT60 (expected -30 +-3): linear interpolation dulls the highs on every trip when a length is fractional. Below 500 Hz all cases gave -29.5 to -30.4 dB, so the loop gain is right. Rejected: widening the tolerance (loosening a threshold) and another interpolation (contradicts the linear-interpolation decision above).
- Processor wiring details (approved 2026-12-18, block 2, commit 7):
  - `MacroCurves` gets `spaceToSize`, `spaceToDiffusion` and `spaceToModulationDepthMs` (SPEC 2.4) with range `static_assert`s, and `int_mod_rate` (0.3 Hz) as a constant. The other fixed values arrive with their slices.
  - Space has a 30 ms smoother (it replaces the loop gain smoother); decay, diffusion and modulation depth are evaluated per sample from it. `int_size` has its own 1 s smoother on its target, clamped to [0.15, 1].
  - The processor owns the SPEC 1.3 times in ms: pre-diffusion delays rounded to whole samples, tank lengths kept fractional (`ms * sampleRate / 1000`), deepest modulation 2 ms.
  - Buffers are sized in `prepareToPlay` for its sample rate and the longest delays and modulation, not for 96 kHz: the rate only changes through `prepareToPlay`, which allocates again. The CLAUDE.md rule is reworded in the wiring commit.
  - The tank's stereo outputs each go through the soft limiter, then the Mix crossfade. `FeedbackDelay` and its tests are removed.
  - Replacement processor tests: wet present (nothing before the unmodulated line 0 at the current size, signal after, at 44.1, 48 and 96 kHz); the tail follows Space (energy 1 s after an impulse higher at Space 0.5 than at 0); sum to mono (left-only `a` gives the same wet as `a / 2` on both) and left differs from right.
- B6 with a sine at -20 dBFS (author, 2026-12-18, option a). At full scale, a jump to Space 1 made 6 + 2 clicks: the sustained 220 Hz tone builds up in the tank at RT60 60 s while the gliding size sweeps the tank modes through it, the wet reaches +7.7 dBFS, the limiter's tanh saturates and the detector (third difference) sees its harmonics. Experiments: limiter bypassed, 0 clicks; size or decay frozen, 0 clicks; slower size ramp, more clicks. Slice 1 passed because 97 ms put 220 Hz off the comb peaks. At -20 dBFS the test still catches missing smoothing: all smoothing removed gave 57 + 60 clicks (Space) and 2 + 2 (Mix); only the size smoothing removed, 104 + 97 (Space); all at the jump. Rejected: pulling a provisional auto gain forward from slice 7.
- Pre-commit hook (author, 2026-12-18, outside the slice plan): the piped lint failure slipped into two commits, so a rule was not enough. `.githooks/pre-commit` runs `scripts/lint.sh` and blocks the commit on failure; docs-only commits skip it. Lint only, not the tests (too slow per commit). clang-tidy now runs in parallel (66 s down to about 20 s). Accepted gaps: lint checks the working tree, not the staged content (`git stash --keep-index` in the hook was rejected: it can lose work if the hook fails halfway); `core.hooksPath` is set once per clone; `--no-verify` bypasses it, which CLAUDE.md forbids. With `core.hooksPath`, committing on a checked-out branch runs that branch's hook and lint script: read changes to `.githooks/` and `scripts/` before committing on someone else's branch (security-reviewer, low).

### Slice 2 plan
- Block 1: done (e1ffc26..81a7c50). The RT60 guard changed from the plan: a Schroeder curve always falls to nothing at the end of a cut render, so "never falls 35 dB" could never trigger; the render must instead last one measured RT60 after the fit starts.
- Block 1, DSP pieces and metrics (the processor does not change), one commit each:
  1. feat: fractional (linearly interpolated) reads in `DelayLine`, with tests of exact values at whole positions and of continuity.
  2. test: render metrics RT60 (Schroeder backward integration, line fit between -5 and -35 dB) and inter-channel correlation, with unit tests: synthetic exponentially decaying noise of known RT60, identical signals (correlation 1), independent signals (near 0).
  3. feat: `Allpass` (Schroeder) and `PreDiffuser` (4 stages), with tests: flat magnitude response at several frequencies, impulse response energy preserved.
  4. feat: normalised 8x8 Hadamard matrix, with an orthogonality test (energy in equals energy out).
- Block 2: done 2026-12-18 (ee7a816..4ef5dd4), with the pre-commit hook added on the way (f479210, 0e0b634, 093637e). Commit 6 was split in two (the modulation source, then the tank using it).
- Block 2, the tank and its wiring (new session):
  5. feat: `FdnTank`: 8 lines, Hadamard mixing, gain per line from `loopGainForDecay(length_i, rt60)`, lengths scaled by `int_size`, two stereo outputs from different combinations of the lines. Unit tests of the decay and of the outputs.
  6. feat: modulation source: seeded smoothed noise on 4 of the 8 lines, depth `int_mod_depth`, fixed rate 0.3 Hz. Tests: deterministic, bounded by the depth, limited slope.
  7. feat: wiring in the processor: `int_size`, `int_diffusion` and `int_mod_depth` columns in `MacroCurves` (the fixed values of SPEC 2.4 as constants in the same file), `FeedbackDelay` removed, the three obsolete processor tests replaced (decisions above). B1, B6, B8, B11, S1, S2, S3, S5 and S6 stay green.
- Block 3, criteria:
  8. test: B2. Mutation: gain per line computed from a fixed length instead of the real one.
  9. test: B9 decorrelation. Mutation: the same output on left and right.
  10. test: B10 RT60. Mutation: line lengths fixed in samples instead of ms. Changed 2026-12-18 (author, option a): that was the wrong mutation for B10 and it survives by design. The tank derives each loop gain from the real length in seconds (`length / sampleRate`), so lengths fixed in samples still give the right RT60; only the room size in ms changes. The processor test "wet present" at 44.1, 48 and 96 kHz (`PluginProcessorTests.cpp`) kills it. B10 is proven instead by "the tank told the rate is always 48 kHz", which it kills. Rejected: an onset-time check in B10 (option b), which would duplicate the processor test.
  11. test: S4. Mutation: loop gain slightly above the one the RT60 asks for.
  12. docs: slice close.
- Block 3: done 2026-12-19 (c5a8569..the slice close commit), with two additions approved on the way: the B9 SPEC change and its test (adcdbb5, 96e39df), and the B6 SPEC row (5a5ec9a).

### Agent mistakes
- The metrics commit was made with clang-tidy failing: the command chained the commit on the test script only, and the lint failure scrolled past. Detected by the agent in the same output; fixed and amended before any push. Lesson: chain the commit on lint and tests together (`lint && test && commit`), never on the last command alone.
- Repeated in block 2 (FdnTank commit): the chain was `lint.sh | tail && test.sh | tail && commit`, and a pipe returns the exit status of `tail`, so the lint failure (format, two missing trailing commas, a constant-seeded `std::mt19937`) did not stop the commit. Detected by the agent in the same output; fixed and amended before any push. Lesson: run the chain under `set -o pipefail`, or do not pipe the gating commands.

### Pending
- Listening check (author, in Live): the modulation is designed to be nearly inaudible (2 to 3 cents of pitch movement at most, at 1.5 ms depth and 0.3 Hz). A more audible movement is a tuning decision, not a defect.
- Risk for block 3: the high-frequency loss of linear interpolation shortens the full-band RT60 (up to about 9 % in the FdnTank unit test, within B2's +-20 %). It depends on frequency relative to the sample rate, so B10 (RT60 within +-10 % across 44.1 to 96 kHz) may not hold. The B10 test will tell; if it fails, revisit the interpolation or how B10 measures, with the author. Done 2026-12-18 (block 3): did not happen. B10 holds within 1 % at every rate. B2 measures every anchor about 11 % short (0.71 s for 0.8, 13.3 s for 15, 53 s at Space 1), within +-20 %.
- SPEC B9 one-sided (author, 2026-12-18: a real product requirement). "Correlation coefficient below 0.5" accepts right = -left (correlation -1), which cancels the reverb when summed to mono. Wording for the B9 row, approved by the author and applied to SPEC on 2026-12-18: `| B9 | Bus layouts: mono in / stereo out and stereo in / stereo out both work. Wet left and right are decorrelated: the absolute value of the correlation coefficient is below 0.5 for a noise input (a strongly negative correlation would cancel the reverb when summed to mono). | Auto |`. Once applied, the B9 render test checks `std::abs(coefficient) < 0.5f` (measured today: -0.001 to 0.072, so it already holds), proven by a mutation that inverts the right output. Done 2026-12-18: 96e39df; the inverted-right mutation survived the old check and is killed by the new one.
- Listening check (author, in Live): until auto gain (slice 7), loud sustained input at large Space builds up in the tank and saturates the wet limiter. If it bothers the author, auto gain is pulled forward.
- Listening check (author, in Live): the pitch glide of the 1 s `int_size` smoother reaches about -8 semitones on the longest line on a 0 to 1 Space jump. The author decides 1 s versus 4 s (about -2 semitones) by ear. Superseded 2026-12-19 (author): the glide is audible on any Space move, so the choice is wider than 1 s versus 4 s; see the slice 6 tuning item under Slice 3 › Pending.
- SPEC 1.3 says the int_size smoother makes "a Space move glide the pitch gently". At about -8 semitones on a 0 to 1 jump that is not accurate. Once the author picks 1 s or 4 s by ear, the agent proposes the exact SPEC wording. Superseded 2026-12-19 (author): the wording follows whatever the slice 6 tuning item decides (Slice 3 › Pending).
- `FdnTank` recomputes its 8 loop gains every sample (8 `pow` calls). Revisit when P1 (CPU) is measured.
- SPEC 1.3 wording for the line lengths and pre-diffusion delays: proposed to the author on 2026-12-18. Done 2026-12-18: approved as drafted and applied to SPEC 1.3. Exact texts:
  - Pre-diffusion, first bullet: `- A chain of 4 allpass filters with fixed delays of 1.4792, 2.2708, 3.3958 and 4.8542 ms (*indicative*). At 48 kHz these are 71, 109, 163 and 233 samples, distinct primes; at other rates the ratios hold. The delays do not scale with Space.`
  - FDN tank, first bullet: `- 8 delay lines whose lengths at size 1 are 99.9792, 117.1458, 136.8542, 160.1458, 187.4792, 219.0208, 256.2708 and 300.0208 ms (*indicative*): log-spaced from 100 to 300 ms, each a prime number of samples at 48 kHz (4799 to 14401). "Mutually prime" cannot hold literally once lengths scale with Space and change with the sample rate; scaling keeps the ratios, which is what avoids common periodicities. Lengths are converted to samples at the current sample rate.`
  - FDN tank, delay lengths bullet: `- Delay lengths scale with int_size (Space): at size 0.15 they span about 15 to 45 ms. int_size has its own slow smoother (1 s, *indicative*) so a Space move glides the pitch gently instead of reading backwards (an accepted chosen aberration).`
- Slice 7: B6 goes back to a full-scale input once auto gain exists (SPEC B6 row, 5a5ec9a). Until then it runs at -20 dBFS.
- Tighten B2's tolerance once the curves are tuned by ear (author, 2026-12-19). Today a loop gain for a 20 % longer RT60 passes both B2 and S4: the measured RT60 is about 11 % short, so +20 % lands at about +7 %, inside B2's +-20 %, and S4 allows twice the RT60 by design. A 30 % longer RT60 is killed by S4.
- Review fix, next session (author, 2026-12-19): the `spaceToSize` `static_assert` in `MacroCurves.h` repeats 0.15 instead of using `dsp::FdnTank::minimumSize`, so tuning one would not update the other.
  - Plan (approved 2026-12-19): 1. `docs:` this plan. 2. `fix:` `MacroCurves.h` includes `../dsp/FdnTank.h` and the `static_assert` uses `dsp::FdnTank::minimumSize`; no linking change (compile-time constant, no ODR use). Proof: a first `spaceToSize` value of 0.14 must fail the build, then reverted. No reviewer run: not required by CLAUDE.md for this change, and slice 2 is closed. Not included: `deepestModulationMs` has no copy in `dsp` (`FdnTank::prepare()` receives it).
  - Done 2026-12-19: the `static_assert` uses `dsp::FdnTank::minimumSize`; with 0.14 as the first value the build failed at it. Lint OK, 118/118 tests (debug and rtsan), pluginval OK. Agent mistake: the 0.14 mutation was reverted with `git checkout` before the fix was committed, which also discarded the fix; it was reapplied before any commit. Commit the change under test before mutating it (as `scripts/mutate.py` already requires).

## Slice 2: Pre-diffusion + FDN tank

- Date: 2026-12-19
- Commits: 6b4a537..the commit that adds this entry
- Usage: to be filled in by the author (ccusage; the agent cannot read the session logs from its sandbox).
- Acceptance criteria introduced (SPEC 4.9): B2, B9 (decorrelation, now with an absolute bound), B10 (RT60 half) and S4 pass, automated, each proven by mutation. The B5 half of B10 waits for Shimmer (slice 3). Earlier ones stay green (B1, B6 at -20 dBFS, B8, B9 layouts, B11, P2, H1, H2, S1, S2, S3, S5, S6, S7). Last run: lint OK, 118/118 tests, pluginval OK (debug and rtsan). Manual: the listening checks under Pending.
- Measured: RT60 about 11 % short of int_decay at every Space anchor (linear interpolation dulls the highs on every trip); within 1 % across 44.1 to 96 kHz; wet left/right correlation -0.001 to 0.072; S4 tail at -205, -139 and -128 dBFS at Space 0, 0.5 and 1.
- Spec issues found: "mutually prime" line lengths cannot hold once lengths scale (SPEC 1.3 reworded); B6 at full scale saturates the wet limiter until auto gain (SPEC B6 reworded); B9 accepted an inverted right channel (SPEC B9 reworded); the SPEC 1.3 "gently" wording for the size glide (pending).
- Plan changes: the planned B10 mutation was the wrong one (plan item 10); commit 6 was split in two; the pre-commit hook was added outside the plan.
- Agent mistakes: see "Agent mistakes" in the running notes (two commits with a lint failure, the second through a pipe hiding the exit status). Also in block 3: a commit made with a Claude attribution line, against the author's standing rule; amended before any push.
- Changes made because of them: the pre-commit hook runs lint; gating commands run under `set -o pipefail`.
- Review findings (code and security reviewers, 2026-12-19, on 6b4a537..5a5ec9a): no blocker, no correctness or real-time bug. To fix in the next session: the duplicated 0.15 in `MacroCurves.h`. Fixed by a SPEC change: B6 input level. Not fixed, by decision (author): absurd or invalid sample rates (as in slice 1; the shortest line stays over one sample at any rate above about 100 Hz); unclamped modulation depth (already bounded by a `static_assert` in `MacroCurves.h`); the pre-commit hook's documented gaps (CI runs `scripts/lint.sh`); CPU cost of 8 `pow` per sample and `%` in `DelayLine` (pending for P1); processor tests that check only ordering and the decay unit test below 500 Hz (covered by the tank tests and B2); the informational notes on the render metrics, the hook and `lint.sh`.

## Slice 3: pitch shifter (running notes)

### Plan decisions (author, 2026-12-19)
- B5 and B10 (pitch) are tested on the isolated shifter in this slice (option A). B5 is written for the whole plugin ("with Shimmer above 0, the wet spectrum..."), but the shifter only enters the loop in slice 4. The render-level B5 and B10 tests, and the Octave + Fifth case, move to slice 4. Rejected: wiring the shimmer path in slice 3 (option B), because without the slice 4 HPF and saturation the regenerating loop has no safety net. Needs a SPEC 4.9 change: approved and applied on 2026-12-19.
- Grain size is the duration of each grain (the window period), the same for every interval. The delay span is `(ratio - 1) x grain`: 80 ms for the octave, about 40 ms for the fifth at the *indicative* 80 ms grain. The value stays indicative and is tuned by ear in slice 6.
- The peak frequency metric is plain C++ (Hann window, DFT on a frequency grid, parabolic refinement). No new JUCE module (`juce_dsp` rejected).
- B10 (pitch) at component level has no proving mutation: a delay-line shifter changes pitch through read speed, which does not depend on the sample rate, so no reasonable mutation breaks it. Accepted on one condition: the render-level B10 (pitch) in slice 4 is proven by mutation. The component test says so in a comment.

### Slice 3 plan
- `PitchShifter` (`src/dsp`, no JUCE): a delay line with two read taps half a period apart, each with a sawtooth delay from `(ratio - 1) x grain` down to 0, each weighted by a Hann window (`sin^2`); the two windows sum to 1. Zero latency: the minimum delay is 0 and the input is written before it is read. Linear interpolation (as in slice 2: a weighted mean never amplifies, so the output never exceeds the input peak). The caller passes the grain in samples (same pattern as `FdnTank`); the processor converts 80 ms in slice 4. `prepare(maxGrainSamples, maxRatio)` allocates; `process(input, ratio, grainSamples)` is `noexcept`.
- One block, one commit each:
  1. docs: this plan.
  2. test: render metric `peakFrequencyHz`, with unit tests: known sines found within 0.1 %, the louder of two sines wins.
  3. feat: `PitchShifter`, with unit tests: DC in gives a constant output once the buffer is filled, output bounded by the input peak, silence in gives silence, deterministic, ratio 1 gives the input back within tolerance.
  4. test: B5 on the component: a 220 Hz sine at ratios 2 and 2^(7/12) has its main peak at 440 and 329.6 Hz within 1 %. Mutation: the delay span not scaled by `(ratio - 1)`.
  5. test: B10 (pitch) on the component at 44.1, 48, 88.2 and 96 kHz, grain converted from ms. No proving mutation (decision above), stated in the test.
  6. docs: slice close.
- Not in this slice: the processor (unchanged), the Interval crossfade (B7) and the gain compensation for Octave + Fifth (slice 4).
- Commit 2: done 2026-12-19 (a46c31d, 1c67c40). A per-bin DFT took 10 s for the unit tests in the debug build, so the metric zero-pads to a power of two and uses an in-place radix-2 FFT (plain C++, 0.3 s). Mutations killed: no parabolic refinement, no Hann window, range ignored, wrong FFT butterfly sign. The Hann window survived the first run (no test needed it); 1c67c40 adds a sine 60 dB below a louder neighbour, which kills it.
- Commit 3: done 2026-12-19 (05bf03b). Added to the planned tests: the grain jumps leave no step in the output (a 50 Hz sine, largest sample-to-sample step below 0.02), because a second tap without its half-grain offset kept DC constant and the output bounded, so only a continuity test kills it. "Ratio 1 gives the input back" allows 1e-6: `w x + (1 - w) x` can differ from x in the last bit. Mutations killed: second tap not offset, windows not complementary, no window, half a sample of latency, reset keeping the phase.

### Agent mistakes
- 1c67c40 was committed after lint (pre-commit hook) and only the peak frequency tests, not the full suite. Detected by the agent right after; the full suite then passed (124/124, debug and rtsan, pluginval OK). Lesson: the commit chain is `lint && test.sh && commit`, also for a one-test change.

### Pending
- SPEC 4.9 rows for slices 3 and 4 (option A): proposed to the author on 2026-12-19. Done 2026-12-19: approved as drafted and applied to SPEC 4.9.
- Slice 4: the render-level B10 (pitch) must be proven by mutation (condition of the decision above).
- Tuning item for slice 6 (author's listening check, 2026-12-19): the reverb sounds very interesting, but the tape-like pitch glide when moving Space is too exaggerated. It is audible on any Space move, not only fast ones: "maybe the knob range is very, very coarse, and the slightest move sounds like tape slowing down". Since it shows on small moves, slower smoothing alone is unlikely to be enough. All options stay listed: slower `int_size` smoothing; a narrower `int_size` range; decoupling size from Space; a crossfade between two tanks (doubles the tank's CPU and complicates Freeze: which tank freezes during a crossfade). Not decided yet; the SPEC 1.3 "gently" wording follows the decision. Agent note: the glide depth grows with how fast the size changes, so a narrower range reduces it on every move, while slower smoothing reduces it but makes Space take longer to settle.
- CPU, informal (author, 2026-12-19): Ableton Live's CPU meter shows about 2 % with one audio track and the plugin (reverb only, no shifter yet). Not a P1 measurement.
