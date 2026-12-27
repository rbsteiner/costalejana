# SPEC.md: Costalejana (v0.3)

> Product definition: `docs/PRODUCT.md`. Framework decision: `docs/adr/001-framework.md`.
>
> Structure of this document:
> 1. Signal architecture
> 2. Parameters and macro mappings
> 3. Acceptance criteria
> 4. Test strategy
>
> All numeric values marked *indicative* are starting points to be tuned by ear. Final values are recorded here once approved by the author.

---

## 1. Signal architecture

### 1.1 Overview

```
                 +------------------------------ dry (stereo, untouched) ---------------------------------------+
                 |                                                                                              v
input ---------->+--> sum to mono --> pre-diffusion --> gate --> (+) --> 8 delay lines --+--> stereo taps --> wet chain --> [Mix] --> output
(mono or stereo)                                       (Freeze)   ^                      |                   (HPF, Tone tilt,  (stereo)
                                                                  |                      |                    auto gain,
                                                                  |                      |                    soft limiter)
                                                                  |                      |
                                                                  +-- Hadamard <--+------+ 7 lines, unchanged
                                                                       matrix     |      |
                                                                                  |      v 1 line
                                                                             loop chain <-- shimmer path
                                                                             (HPF, Tone tilt,  (low-pass, granular pitch
                                                                              saturation)       shifter, 2 voices,
                                                                                                amount = Shimmer)
```

### 1.2 Bus layout

- Input: mono or stereo. Output: always stereo.
- Supported layouts: mono in / stereo out, stereo in / stereo out. This keeps the plugin host-agnostic (Ableton Live always feeds stereo; other hosts may feed mono).
- The wet path is mono to stereo: input channels are summed to mono before the tank. Stereo width comes from decorrelated output taps of the FDN.
- The dry path is never processed (product principle 5): stereo input keeps its channels as they are; mono input is copied to both output channels at unity gain (no pan law attenuation).

### 1.3 Components

#### Input stage
- Sum to mono: `(L + R) * 0.5` for stereo input; mono input used as is.

#### Pre-diffusion
- A chain of 4 allpass filters with fixed delays of 1.4792, 2.2708, 3.3958 and 4.8542 ms (*indicative*). At 48 kHz these are 71, 109, 163 and 233 samples, distinct primes; at other rates the ratios hold. The delays do not scale with Space.
- Purpose: smear transients before they enter the tank, so percussive input does not produce audible discrete echoes.
- Diffusion amount driven by Space (section 2).

#### Freeze input gate
- A smoothed gain on the pre-diffusion output that fades the tank input to zero when Freeze engages and back when it releases. Fade time follows Space (see 1.4). It sits after pre-diffusion so the allpass tails do not keep feeding a lossless loop: the tank gets exactly zero.

#### FDN tank
- 8 delay lines whose lengths at size 1 are 99.9792, 117.1458, 136.8542, 160.1458, 187.4792, 219.0208, 256.2708 and 300.0208 ms (*indicative*): log-spaced from 100 to 300 ms, each a prime number of samples at 48 kHz (4799 to 14401). "Mutually prime" cannot hold literally once lengths are scaled by int_size and change with the sample rate; scaling keeps the ratios, which is what avoids common periodicities. Lengths are converted to samples at the current sample rate.
- Mixing matrix: 8x8 Hadamard (orthogonal, normalised). This guarantees energy preservation at unity loop gain, which makes Freeze stable by construction.
- Line lengths are fixed: `int_size` is a fixed value (0.65, so the lines span about 65 to 195 ms), and Space does not change it. Changing the length of a line that already holds sound reads it faster or slower and shifts its pitch, a tape-like glide that is unusable by ear (sound exploration, round A, 2026-12-21). Space sets the decay, the diffusion and the modulation depth (D8).
- Each delay line read with interpolation (needed for modulation).
- Modulation: slow, smoothed noise (seeded, deterministic) applied to a subset of delay lengths to avoid metallic resonances. Depth driven by Space.
- Output: two different linear combinations of the 8 lines feed the left and right wet outputs (decorrelated taps).

#### Shimmer path (inside the feedback loop, on one line)
- One of the 8 delay lines, the shortest, goes through the shimmer path and the loop chain before the Hadamard matrix. The matrix spreads the result over all the lines, so the shifted signal reaches the whole tank trip after trip. The other 7 lines go straight to the matrix. Rationale: a filter on all 8 lines acts on the whole signal on every trip, and the accumulated loss shortens the RT60 by 22 to 50 % (B2 fails); shifting more lines costs more CPU, and two lines had an unwanted resonance (author's listening check, 2026-12-19).
- Low-pass before each voice: two first-order low-passes in series, each with its cutoff at 0.75 x (sample rate / 2) / pitch ratio (*indicative*; at 48 kHz, 9 kHz for the octave and 12 kHz for the fifth). Reading faster than the input was written folds the content above (sample rate / 2) / ratio back as inharmonic tones; the low-pass reduces it before it enters the loop. It acts on the shifted signal only.
- Pitch shifter: two-grain delay-line granular shifter with overlapping Hann windows (constant-sum crossfade) and phase-aligned grain restarts. A grain lasts the same time whatever the interval. When a grain restarts, its starting delay is moved later by 0 to 15 ms (*indicative*), to the offset where the recent input best matches itself (normalised cross-correlation over 10 ms, *indicative*) at the distance the two grains will have, so the crossfade joins two copies in phase and a steady tone keeps its exact pitch. The search runs during the half grain before each restart, a fixed number of offsets per sample, so it never causes a burst of CPU. No reported latency: the 0 to 15 ms variable delay applies to the shifted signal only, and the dry path is untouched. Grainy artefacts on changing material are an intended part of the sound (product principle 1); a warble or a detuned pitch on a steady tone is not (author's listening check, 2026-12-19).
- *Indicative* grain size: 50 to 100 ms.
- Two voices, +12 and +7 semitones, always run. The interval mode sets their gains, and a change of Interval ramps them (*indicative:* 30 ms), so no pitch ratio ever jumps:
  - Octave: +12 at gain 1, +7 at 0.
  - Fifth: +7 at gain 1, +12 at 0.
  - Octave + Fifth: both at 0.707 (equal power).
- Shimmer amount: linear crossfade between the line's unshifted and shifted signal (section 2). At 0 the line passes unshifted.

#### Loop chain (inside the feedback loop, on the same line, after the shimmer path)
In this order:
1. **High-pass filter, fixed**, first order (*indicative:* around 100 Hz). Limits low-end build-up. Not user-controllable in v1.
2. **Tone tilt**: first-order low cut and high cut moving together, driven by Tone.
3. **Soft saturation**, `tanh(k x) / k` with `k` = `int_saturation_drive` (0 = no saturation). Adds warmth. It never amplifies.

No DC blocker: the fixed high-pass runs before the saturation, so the saturation never sees DC, and while frozen DC can neither enter (gated input) nor be made (saturation bypassed). The DC that the input leaves in the lines stays bounded, and the wet output chain removes it (slice 5 measurements, 2026-12-24).

The loop does not rely on the saturation for stability: every line has a decay gain below 1 (Freeze aside), the matrix preserves energy, and no stage of the loop chain adds energy, although a filter can raise a peak. The shimmer path is not covered by this argument: the 0.707 gains of Octave + Fifth keep the power only while the two voices are unrelated, and two fully coherent voices would give the line a gain of up to 1.22 at Shimmer 1 (amount 0.53). S3 checks the whole loop.

#### Wet output chain
In this order, on each channel:
1. **High-pass filter, fixed**: same type and cutoff as in the loop chain. All the wet signal goes through it (PRODUCT.md section 5), and it removes DC, which the loop chain removes from one line only and not at all while frozen.
2. **Tone tilt**: same filters and cutoffs as in the loop chain. In the loop, Tone shapes how the tail evolves; here it sets the colour of the whole wet signal without shortening the decay.
3. **Automatic gain compensation**: keeps the wet level roughly constant across Space and Shimmer settings. A static table (data in MacroCurves, like the macro curves), calibrated on the unweighted RMS of the recorded fixtures to a target level chosen by ear; recalibrated whenever a Space or Shimmer curve or the tank changes.
4. **Soft limiter**: the wet signal never exceeds -0.1 dBFS.

#### Mix
- Equal-power crossfade between dry and wet.
- At Mix = 100% the output is wet only (return track use).

### 1.4 Freeze behaviour

When Freeze engages:
1. Tank input fades to zero.
2. Shimmer path fades out of the loop: the frozen pad holds still and does not keep rising (author decision: "frozen means frozen").
3. Loop gain goes to unity (lossless FDN).
4. Tone tilt and the fixed HPF are bypassed inside the loop with a crossfade. Rationale: any filter left in a lossless loop keeps removing energy and the frozen pad would slowly darken or thin out. The filters of the wet output chain stay active: they are outside the loop, so their effect does not accumulate, and Tone can still colour the frozen pad.
5. Line lengths move to whole samples and the modulation depth to zero during the transition: interpolated reads between samples would darken the pad on every trip.
6. Soft saturation is bypassed with the same crossfade: at unity loop gain its loss at high level would make a loud pad fade.

Transition time for all of the above follows Space: near-instant (*indicative:* about 20 ms) at minimum Space, slow (*indicative:* about 2 s) at maximum. Always click-free.

When Freeze releases, the steps reverse with the same transition time, and the pad decays naturally according to the current settings.

The dry signal is unaffected by Freeze: the musician can keep playing over the frozen pad.

Freeze already on when the plugin is prepared (a set opened, an offline render) takes effect at once, without a transition, so it freezes an empty tank: the wet stays silent until Freeze is released. Freezing a sound in a render needs Freeze automated from off to on.

### 1.5 General requirements

- **Sample rates:** 44.1 kHz to 96 kHz. All times defined in milliseconds or seconds, never in samples.
- **Block sizes:** any block size the host provides, including variable sizes.
- **Latency:** zero reported latency.
- **Parameter smoothing:** every user parameter is smoothed (*indicative:* 20 to 50 ms) so that any control movement is click-free.
- **Determinism:** all randomness uses fixed seeds. Same settings and same input produce the same output.
- **Real-time safety:** no memory allocation, no locks, no I/O, no exceptions and no logging on the audio thread. All buffers are allocated in `prepareToPlay`, sized for the maximum supported sample rate and delay lengths.
- **Denormals:** denormal protection enabled for the audio thread (flush-to-zero).

### 1.6 Decision log

| # | Decision | Rationale | Alternatives kept for later |
|---|---|---|---|
| D1 | FDN tank (8 lines, Hadamard) | Lossless at unity gain, so Freeze is stable by construction; Space goes cleanly from a short decay to an endless one | Dattorro plate (see experiments) |
| D2 | Two-grain granular pitch shifter with phase-aligned grain restarts | No reported latency, cheap, keeps the exact pitch of steady tones; chords still wobble somewhat (known limitation, decided in slice 4). The plain two-grain shifter warbled and sounded out of tune (rejected by ear, 2026-12-19) | Phase vocoder (prototyped 2026-12-19, rejected by ear), PSOLA |
| D3 | Shimmer inside the feedback loop | Intervals build up over time and blend into the tail. Kept after the sound exploration (2026-12-22): the metallic sound came from the amount, not the structure; at the same shimmer level, returning the shifted signal through the input diffusers sounded no different | Shimmer as a parallel path (no accumulation); shifter fed from the tank output and returned through the input diffusers, g = 0.6 x amount (exploration variant B2), if the shimmer leads again on long drones |
| D4 | Freeze holds still (shimmer out of loop) | Matches the product: Freeze holds the current pad | Endless rising freeze |
| D5 | Mono-to-stereo wet path | Width comes from decorrelated taps; half the CPU of true stereo; standard for pad-oriented reverbs | True stereo-to-stereo (see experiments) |
| D6 | Saturation inside the loop, on the shifted line | Character. Loop stability comes from the decay gains, not from the saturation | Hard clipping, no saturation, saturation on all lines |
| D7 | Shimmer path and loop chain on one of the 8 lines; Tone also on the wet output | Holds the RT60 (criterion B2), one shifter per voice; confirmed on the author's recordings through the whole processor (sound exploration, 2026-12-22) | Chain on all 8 lines (fails criterion B2), two shifted lines (resonance), shimmer on a long modulated line (exploration variant B1) |
| D8 | Fixed tank size: Space sets how long the sound rings, not the line lengths | A line length that changes while the line holds sound shifts its pitch (tape-like glide, unusable by ear). At a fixed size of 0.65, Space 0 still sounds like a room (sound exploration, 2026-12-22) | Narrower size range (still glides), crossfade between two tanks (artefacts, double CPU); see PRODUCT.md section 8, "Clouds" |

### 1.7 Experiments backlog (not v1)

- **Dattorro plate tank** as an alternative character, compared by ear against the FDN.
- **True stereo-to-stereo** wet path, if the mono-to-stereo image proves limiting.

---

## 2. Parameters and macro mappings

### 2.1 Two layers of parameters

- **User parameters** (section 2.2): the controls defined in PRODUCT.md. The only parameters exposed to the host in release builds. Automatable and mappable with the host's MIDI mapping.
- **Internal parameters** (section 2.3): the raw DSP values. Never set directly by the user in release builds; they are computed from the user parameters through **macro mappings** (section 2.4).

In **dev builds** (section 2.5) the internal parameters are also exposed, so they can be tuned by ear.

### 2.2 User parameters

Parameter IDs are a public contract: hosts store automation and sessions by ID. **Once released (even to the author's own Live sessions), an ID never changes.** Display names may change.

| ID | Name | Type | Range | Default | Display | Notes |
|---|---|---|---|---|---|---|
| `space` | Space | float | 0 to 1 | 0.60 | 0 to 100 % | Macro, see 2.4 |
| `shimmer` | Shimmer | float | 0 to 1 | 0.40 | 0 to 100 % | Macro, see 2.4 |
| `tone` | Tone | float | 0 to 1 | 0.50 | 0 to 100 % (50 % = neutral) | Macro, see 2.4 |
| `mix` | Mix | float | 0 to 1 | 0.35 | 0 to 100 % | Equal-power dry/wet. Default suits insert use |
| `interval` | Interval | choice | Octave, Fifth, Octave + Fifth | Octave | Choice name | Changes crossfaded, never switched abruptly |
| `freeze` | Freeze | bool | off, on | off | Off / On | Transition time follows Space |

All float parameters are smoothed (section 1.5).

### 2.3 Internal parameters

| ID | Meaning | Range (*indicative*) | Unit |
|---|---|---|---|
| `int_decay` | Reverb decay time (RT60) | 0.8 to 60 | s |
| `int_size` | Scale factor applied to FDN delay lengths | 0.15 to 1.0 | factor |
| `int_diffusion` | Pre-diffusion allpass gain | 0.4 to 0.75 | gain |
| `int_mod_depth` | Modulation depth of FDN delay lengths | 0 to 2 | ms |
| `int_mod_rate` | Modulation speed | 0.05 to 1 | Hz |
| `int_shimmer_amount` | Share of pitch-shifted signal in the line that carries the shimmer path | 0 to 0.8 | ratio |
| `int_grain_size` | Pitch shifter grain size | 30 to 150 | ms |
| `int_tilt_lowcut` | Tone tilt low cut frequency | 20 to 400 | Hz |
| `int_tilt_highcut` | Tone tilt high cut frequency | 1500 to 16000 | Hz |
| `int_hpf` | Fixed loop high-pass frequency | 40 to 200 | Hz |
| `int_saturation_drive` | Loop saturation drive | 0 to 1 | amount |
| `int_freeze_time` | Freeze transition time | 0.02 to 2 | s |

Decay is specified as RT60 (time for the reverb to fall by 60 dB) rather than as a raw feedback gain. The loop gain per line is derived from RT60 and the current delay lengths. Rationale: RT60 is meaningful to a musician and directly measurable in tests.

### 2.4 Macro mappings

Each macro drives one or more internal parameters through a **curve**. Curves are **data, not code**: each one is a breakpoint table (macro value to internal value) interpolated between points, defined in a single source file (`MacroCurves`). Tuning a macro means editing a table, never touching DSP code.

Starting curves (*indicative*, five breakpoints at macro 0, 0.25, 0.5, 0.75, 1). These are replaced by the values found in the tuning sessions (2.6).

**Space**

| Space | `int_decay` (s) | `int_diffusion` | `int_mod_depth` (ms) | `int_freeze_time` (s) |
|---|---|---|---|---|
| 0.00 | 0.8 | 0.45 | 0.1 | 0.02 |
| 0.25 | 2.5 | 0.55 | 0.3 | 0.15 |
| 0.50 | 6 | 0.65 | 0.6 | 0.5 |
| 0.75 | 15 | 0.70 | 1.0 | 1.0 |
| 1.00 | 60 | 0.75 | 1.5 | 2.0 |

**Shimmer**

The previous curve times 2/3 (sound exploration, 2026-12-22).

| Shimmer | `int_shimmer_amount` |
|---|---|
| 0.00 | 0.0 |
| 0.25 | 0.067 |
| 0.50 | 0.2 |
| 0.75 | 0.333 |
| 1.00 | 0.533 |

**Tone** (0.5 is neutral)

| Tone | `int_tilt_lowcut` (Hz) | `int_tilt_highcut` (Hz) |
|---|---|---|
| 0.00 (dark) | 20 | 1500 |
| 0.25 | 40 | 4000 |
| 0.50 | 80 | 8000 |
| 0.75 | 180 | 12000 |
| 1.00 (bright) | 400 | 16000 |

**Fixed internal values** (not driven by any macro in v1, tuned once by ear): `int_size` (0.65, D8), `int_grain_size` (*indicative* 80 ms), `int_hpf` (*indicative* 100 Hz), `int_saturation_drive` (*indicative* 0.3), `int_mod_rate` (*indicative* 0.3 Hz).

### 2.5 Dev mode

- Enabled by a CMake option: `COSTALEJANA_DEV_MODE=ON`. Off by default. Release builds never contain dev parameters.
- In dev mode:
  - All internal parameters (2.3) are exposed to the host as extra parameters, prefixed `DEV`.
  - A `dev_override` switch selects the source of internal values: **macros** (computed from user parameters, as in release) or **manual** (taken directly from the DEV parameters).
  - A **"Snapshot"** button writes the current values of all user and internal parameters to a timestamped JSON file in a fixed folder (for example `~/Music/Costalejana/snapshots/`). File writing happens on the message thread, never on the audio thread.
- The generic JUCE editor is enough for dev mode; no custom interface needed.

Snapshot format (example):

```json
{
  "timestamp": "2026-12-10T21:14:03",
  "label": "space_050_drone",
  "user": { "space": 0.5, "shimmer": 0.4, "tone": 0.5, "mix": 0.35, "interval": "Octave", "freeze": false },
  "internal": { "int_decay": 7.2, "int_size": 0.6, "int_diffusion": 0.66, "int_mod_depth": 0.7, "...": "..." }
}
```

### 2.6 Tuning protocol

Goal: replace the indicative curves with curves chosen by ear. Done in short sessions once the DSP slices are working.

**Before each session**
- Headphones, at moderate and constant volume. Reverb tails tire the ear fast; stop after 30 to 40 minutes.
- Three fixed reference sources, always the same: a sustained drone (e.g. Volca Modular), a single strummed guitar chord, and a short percussive sound (to check diffusion).
- Mix at 100 % while tuning the wet sound, so the dry does not mask it.

**For each macro, one session**
1. Set `dev_override` to manual.
2. For each anchor point (0, 0.25, 0.5, 0.75, 1), adjust the related internal parameters until the sound matches the intent for that point (table below). Take a snapshot labelled with the macro and point.
3. Check the in-between: switch to macros mode, sweep the macro slowly from 0 to 1 and listen for jumps, dead zones or sudden changes. Note any.

**Intent for each anchor point** (to be refined by the author)

| Point | Space | Shimmer | Tone |
|---|---|---|---|
| 0 | Short, barely a tail | No shimmer at all | Very dark, muffled |
| 0.25 | A short tail | A hint of an octave in the tail | Warm |
| 0.5 | Long tail | Clear shimmer, still subordinate to the reverb | Neutral |
| 0.75 | Very long, tail over 10 s | Clearly felt, still under the reverb | Bright |
| 1 | Endless, almost frozen | Most shimmer, still blended, never metallic or harsh | Very bright, airy, never piercing |

**After each session**
- Snapshots are turned into the curve tables in 2.4 (the author can bring them to a review session to fit the curves).
- Sweeps that revealed jumps get extra breakpoints at the problem area.
- Approved curves are recorded in this document and become the baseline for the reference renders used in testing (section 4).

## 3. Acceptance criteria

Every criterion has an ID, a measurable condition and the way it is verified. **Auto** means an automated test (section 4). **Ear** means the author listens and approves. Thresholds marked *indicative* may be adjusted after the first measurements, and the change is recorded here.

Unless stated otherwise, test inputs peak at 0 dBFS and renders run at 48 kHz.

### 3.1 Safety (S)

| ID | Criterion | Verified |
|---|---|---|
| S1 | Output never contains NaN or Inf, for any parameter combination and any test signal (including silence, impulses, full-scale noise and full-scale sine). Checked with a seeded random sweep over the parameter space. | Auto |
| S2 | With Mix at 100 %, output peak never exceeds -0.1 dBFS. (With Mix below 100 % the dry signal passes untouched, so total level is the host's responsibility.) | Auto |
| S3 | No runaway: with Space and Shimmer at 1 and Freeze off, after 2 s of white noise peaking at -50 dBFS, the short-term RMS (400 ms windows) never rises more than 1 dB above its level 2 s after the input stopped, over 120 s. The low input level keeps a healthy loop below the wet limiter, so the limiter cannot hide a runaway. | Auto |
| S4 | With Freeze off, after the input stops, output falls below -100 dBFS within 2 x RT60 of the current setting (plus 1 s margin). | Auto |
| S5 | Processing silence does not cost more than 1.5 x the time of processing a normal signal (no denormal CPU spikes). Silence is the tail of an impulse decaying into silence at Space 0; the normal signal is white noise. That tail also contains no subnormal values. | Auto |
| S6 | DC offset: mean of the output over 10 s is below 1e-4, for inputs peaking at -20 dBFS. A sustained full-scale tone is not a realistic input: it saturates the wet limiter, and limiting an asymmetric wave leaves a constant. | Auto |
| S7 | No allocation, lock or blocking call on the audio thread (RealtimeSanitizer clean in debug renders, if available on the toolchain; see 4.5). | Auto |

### 3.2 Behaviour (B)

| ID | Criterion | Verified |
|---|---|---|
| B1 | Dry integrity: with Mix at 0, output equals input within 1e-6 per sample (null test). | Auto |
| B2 | Decay: with Shimmer at 0, measured RT60 is within ±20 % of `int_decay` at Space anchors 0, 0.25, 0.5 and 0.75; at Space 1, RT60 is at least 30 s. | Auto |
| B3 | Freeze hold: with Freeze on, the RMS in 2 s windows stays within ±1 dB of the first window over 60 s, and spectral centroid drifts less than 10 % (the pad does not keep rising). | Auto |
| B4 | Freeze engage and release are click-free at Space 0, 0.5 and 1. | Auto (click detector) + Ear |
| B5 | Shimmer pitch: with a 220 Hz sine input and Shimmer above 0, the wet spectrum shows a peak at 440 Hz (Octave), 329.6 Hz (Fifth) or both (Octave + Fifth), within ±1 % in frequency. With Octave or Fifth, the peak of the voice that is not chosen is at least 30 dB below the chosen one. | Auto |
| B6 | Jumping any float parameter from 0 to 1 (and back) within one block produces no click. The input sine is at -20 dBFS: a sustained full-scale sine is not a realistic input, and at large Space it builds up in the tank until the wet limiter saturates, whose harmonics the click detector would report. | Auto (click detector) |
| B7 | Changing Interval while sound is playing produces no click. | Auto (click detector) |
| B8 | Determinism: two renders with the same input, settings and build are bit-identical. | Auto |
| B9 | Bus layouts: mono in / stereo out and stereo in / stereo out both work. Wet left and right are decorrelated: the absolute value of the correlation coefficient is below 0.5 for a noise input (a strongly negative correlation would cancel the reverb when summed to mono). | Auto |
| B10 | Sample rates 44.1, 48, 88.2 and 96 kHz: RT60 within ±10 % of the 48 kHz value, and B5 holds at every rate. | Auto |
| B11 | Block size independence: renders with block sizes 1, 32, 128, 1024 and a seeded random variable size differ by less than 1e-6 per sample. | Auto |
| B12 | Auto gain: with Tone 0.5, Octave + Fifth and Mix at 100 %, the wet RMS of each recorded fixture (guitar_chord, volca_drone, guitar_phrase) over its whole length spans at most 3 dB (±1.5 dB) across the Space anchors 0, 0.25, 0.5, 0.75 and 1, at Shimmer 0, 0.5 and 1. | Auto |

### 3.3 Performance (P)

| ID | Criterion | Verified |
|---|---|---|
| P1 | CPU: worst case (Octave + Fifth, Space 1, Shimmer 1) uses less than 3 % of one core at 48 kHz with 128-sample blocks, Release build, on the author's Mac. Measured as render time: 60 s of audio rendered in under 1.8 s. *Indicative.* | Auto (local only, not in CI) |
| P2 | Reported latency is zero. | Auto |

### 3.4 Host integration (H)

| ID | Criterion | Verified |
|---|---|---|
| H1 | Passes pluginval at strictness level 8. | Auto |
| H2 | State round trip: saving and reloading restores every user parameter exactly. | Auto |
| H3 | Loads in Ableton Live 12; all user parameters appear, can be automated and can be mapped with MIDI Map mode. | Ear (manual check) |
| H4 | In release builds, no DEV parameter is visible to the host. | Auto |

### 3.5 Character (C)

| ID | Criterion | Verified |
|---|---|---|
| C1 | Reference renders (section 4.4) are approved by the author by ear. | Ear |
| C2 | No setting produces a harsh, piercing or painful sound (PRODUCT.md, success criteria). | Ear |
| C3 | Sweeping each macro from 0 to 1 has no audible jumps or dead zones. | Ear |

---

## 4. Test strategy

### 4.1 Layers

| Layer | What it checks | Tool | Runs |
|---|---|---|---|
| Unit tests | Individual DSP components in isolation | Catch2 v3 | Every build, CI |
| Render tests | The whole processor, rendering audio offline and measuring it | Render harness + metrics (4.3) | Every build, CI |
| Approval tests | Sound has not changed unexpectedly against approved references | Render harness + reference metrics (4.4) | Every build, CI |
| Real-time safety | No allocations, locks or blocking calls on the audio thread | RealtimeSanitizer (4.5) | Debug build, CI if available |
| Plugin validation | Host compatibility, state, parameters, threading | pluginval | CI |
| Listening | Character, musicality | The author's ears | Per slice |

Rule of thumb: **tests protect safety and behaviour; the ear decides character.** A test never claims something "sounds good".

### 4.2 Unit tests (examples)

- Delay line: reading at delay N returns the sample written N samples earlier; interpolated reads are continuous.
- Hadamard matrix: orthogonal (energy in equals energy out, within float tolerance).
- Grain shifter: a sine at f comes out with its main peak at f x ratio; output stays bounded.
- Filters: response at cutoff within tolerance of -3 dB.
- Macro curves: interpolation hits every breakpoint exactly and is monotonic where the table is monotonic.

### 4.3 Render harness and metrics

A console executable (`costalejana-render`) that instantiates the processor without any host, feeds it a test signal with a given parameter script and block size, and writes the output (WAV) plus measured metrics (JSON).

Built incrementally. Slice 0 provides the render library (generated signals, block-size plans, NaN/Inf check) used by the render tests. The `costalejana-render` executable (WAV and JSON output) is added in the first slice that needs to listen to renders. Pink noise is added when a metric needs it; slice 0 uses white noise.

**Test signals**
- Generated in code, deterministic: silence, impulse, 220 Hz sine, seeded pink noise, sine sweep.
- Stored in `tests/fixtures/`, stereo, 48 kHz, 24-bit. Recorded by the author, 18 to 21 s: a drone (`volca_drone.wav`), a single guitar chord (`guitar_chord.wav`) and a short guitar phrase (`guitar_phrase.wav`). Generated by the agent and approved by ear by the author, dry, 909-style, five hits 3 s apart, 15 s: `kick_hits.wav`, `snare_hits.wav` and `rimshot_hits.wav`.

**Metrics** (shared library used by render and approval tests)
- Peak, windowed RMS, DC mean, NaN/Inf check.
- RT60 by Schroeder backward integration.
- Spectral peaks and spectral centroid (FFT).
- Click detector: the third difference of the signal (a cheap high-pass) is measured as RMS in 1 ms windows; a window more than 12 dB (*indicative*) above the median of the surrounding 50 ms is a click. Windows below an absolute floor of -120 dB (*indicative*) are ignored and the median is floored there, so silence does not make every sound a click.
- Inter-channel correlation.
- Processing time.

### 4.4 Approval tests (reference renders)

Similar to snapshot testing in web development:

1. A fixed set of scenarios (fixture x settings) is rendered.
2. The first time, the author listens to each render. If approved, its metrics are stored in `tests/reference/` as JSON (the WAV is kept locally for listening, not committed if large).
3. On every later run, the new metrics are compared against the approved ones with tolerances.
4. If a scenario drifts outside tolerance, the test fails with "sound changed, needs listening". The author listens to the new render and either approves it (`scripts/approve.sh <scenario>`, which updates the reference) or treats it as a regression.

Approval is always a human decision. The agent may run the script only when the author explicitly asks.

### 4.5 Real-time safety

- Debug build compiled with Clang RealtimeSanitizer (`-fsanitize=realtime`) and `processBlock` marked as a real-time context. Any allocation, lock or blocking call inside it fails the run.
- Apple Clang does not support `-fsanitize=realtime` (checked with Apple Clang 17). RealtimeSanitizer runs with Homebrew LLVM (verified with 23.1.7), used only by the `rtsan` CMake preset and for `clang-tidy`/`clang-format`; Apple Clang remains the default compiler.
- In addition, and on every toolchain, the test binary overrides global `new`/`delete` with an allocation counter and asserts zero allocations during `processBlock`.

### 4.6 Commands

- `scripts/test.sh`: configures, builds and runs every automated layer locally (unit, render, approval, RT safety, pluginval).
- `ctest` from the build directory runs unit, render and approval tests.
- Presets: `debug`, `release`, `live` (RelWithDebInfo; the only preset that copies the VST3 to the user's plugin folder, for testing in Live) and `rtsan` (4.5). Rationale in ADR-002.

### 4.7 Continuous integration

- GitHub Actions on a macOS runner: configure, build (Release and Debug), run unit, render and approval tests, run pluginval, run RT safety checks if the toolchain supports them.
- P1 (CPU) is not checked in CI: runner hardware varies. It is measured locally on the author's Mac.
- Cost note: macOS runner minutes are expensive on private repositories. The repository is intended to be public, where standard runners are free; check current GitHub pricing before making it private.

### 4.8 Definition of done (per slice)

A slice is done when:
1. All automated tests pass, locally and in CI.
2. The acceptance criteria relevant to the slice (4.9) are covered by tests.
3. No new compiler or clang-tidy warnings.
4. The author has listened to the result and approved any changed reference renders.
5. If the agent made a significant mistake during the slice, it is noted in `docs/PROCESS.md`: what happened, how it was detected, what changed in the instructions or tests to prevent it.

### 4.9 Criteria per slice

| Slice | Content | Criteria introduced |
|---|---|---|
| 0. Walking skeleton | Pass-through plugin with the six user parameters (2.2) declared but without DSP effect (output is always dry, Mix ignored), build, test harness, CI, pluginval, loads in Live | B1, B8, B9 (layouts only), B11, P2, H1, H2, H3, S1, S7 |
| 1. Delay line + feedback | Basic loop with smoothing, soft limiter on the wet output | B6, S2, S3 (basic), S5, S6 (basic: zero-mean inputs only, until the DC blocker) |
| 2. Pre-diffusion + FDN tank | The reverb itself | B2, B9 (decorrelation), B10 (RT60), S4 |
| 3. Pitch shifter | Grain shifter, tested alone | B5 and B10 (pitch) on the isolated shifter: a 220 Hz sine comes out with its main peak at 440 Hz (ratio 2) or 329.6 Hz (ratio 2^(7/12)) within ±1 %, at every sample rate of B10 |
| 4. Shimmer loop + loop chain | Shifter in the loop (Octave + Fifth with gain compensation), HPF, Tone, saturation, DC blocker | B5 and B10 (pitch) on the whole processor, all three intervals, B10 (pitch) proven by mutation; S3 (full), S6 (full), B7 |
| 5. Auto gain + Freeze | First block: automatic gain compensation (1.3), at a target wet level chosen by ear on the recorded fixtures. Then Freeze behaviour and transitions | B12; B3, B4 |
| 6. Macros + dev mode | Macro curves, dev mode, snapshots, tuning sessions; auto gain recalibrated when a Space or Shimmer curve changes | H4, C3 |
| 7. Polish | Final tuning, reference renders | P1, C1, C2 |
