# PRODUCT.md (v0.2)

> Working title: **Costalejana**
> Status: Phase 1 (product definition). Not yet a technical spec.

## 1. Vision

A shimmer reverb with very few controls that washes a sound (a drone, a guitar chord, a synth line) into a pad, with rising intervals woven into it as a supporting layer.

It is an instrument for finding sounds, not a surgical mixing tool. Think of a vintage camera lens with odd aberrations that make the picture warm and artistic, rather than a perfectly corrected modern lens.

## 2. Who it is for

- Musicians and producers working with drones, ambient, post-metal, doom, shoegaze and similar textures.
- People who play first and tweak later: they want something that sounds good in seconds, not a parameter screen to study.
- Primary user (v1): the author, using Ableton Live 12 with guitar, bass and hardware synths (e.g. a Volca Modular drone).

## 3. Core use cases

1. **Drone to pad**: a static drone goes in, an evolving pad comes out, with octaves and fifths rising gently inside it.
2. **Chord wash**: a guitar chord is played once and blooms into a long harmonic cloud.
3. **Freeze and play over**: the pad is frozen and the musician keeps playing dry on top of it.
4. **Hands-on performance**: controls are mapped to a MIDI keyboard (e.g. Arturia) and moved live.

## 4. Product principles

1. **Character over precision.** Imperfections are allowed and welcome when they are chosen: a slightly grainy pitch shifter, subtle drift, soft saturation in the feedback loop. Unchosen imperfections (clicks, runaway feedback, digital harshness, a pitch glide when a control moves) are bugs.
2. **Few controls, each one musical.** A control describes what the musician hears ("Space"), not what the DSP does ("feedback coefficient"). One knob may move several internal parameters.
3. **Safe by default.** No setting should produce a sound that is dangerous to ears or speakers. The plugin manages its own output level.
4. **Reproducible.** Any randomness is seeded, so the same settings on the same audio always bounce the same result.
5. **Dry path untouched.** The dry signal passes through with no latency and no colouring.
6. **The shimmer supports, never leads.** Its intervals (+7, +12) add musicality and harmonic richness that is felt rather than heard, blended into the reverb with gentle rises and falls over the original audio. Not an orchestra on top of it. A shimmer that sounds metallic, detached or like a separate instrument is a bug.

## 5. Controls (v1)

| Control | Type | What the musician hears | Internally drives (indicative, defined in SPEC) |
|---|---|---|---|
| Space | Knob | How long the sound rings, from a short tail to an endless one | feedback, diffusion, modulation depth |
| Shimmer | Knob | How much harmonic shimmer blends into the reverb | pitch shifter gain inside the feedback loop |
| Tone | Knob | Dark to bright | low cut and high cut inside the loop, as a tilt |
| Mix | Knob | Dry to wet | equal-power dry/wet crossfade |
| Interval | Selector | Octave / Fifth / Octave + Fifth | pitch shift interval(s) |
| Freeze | Button | Holds the current pad indefinitely | feedback at unity, input to the tank muted |

No output level knob: the plugin applies automatic gain compensation and a soft limiter on the wet signal.

No low cut knob: the wet signal always goes through a fixed, internal high-pass filter, so low end cannot build up in the feedback loop. The dry signal is never filtered (see principle 5), which is why a low cut placed after the plugin in the host is not an equivalent solution.

## 6. Behaviour in the host

- **Primary placement: insert** on the track, with Mix used to blend. This is the main design target.
- **Secondary placement: return track** with Mix at 100%. Must work without special configuration.
- **Freeze on insert**: the dry signal keeps playing over the frozen pad.
- **Freeze transition**: always click-free. The transition time follows Space (short Space: near-instant hold; long Space: slow fade into the frozen state). No extra control.
- **MIDI control**: all controls are exposed as automatable host parameters, so they can be mapped with the host's own MIDI mapping (Ableton MIDI Map mode). No internal MIDI handling in v1.

## 7. Formats and platforms (v1)

- VST3. Must load and work in Ableton Live 12.
- **macOS only.** Built for the author's own machine. v1 is a personal tool, not a public release.
- If it is ever published: universal binary (Apple Silicon and Intel), code signing and notarization, and a decision on Windows. All out of scope for now.

## 8. Out of scope for v1

- Internal MIDI learn.
- MIDI notes controlling the shimmer interval (candidate for v2: very musical with drones).
- Downward intervals (octave down) and a user-facing wet low cut, as **one linked feature** (candidate for v2). A downward shift inside the feedback loop cascades low end, so the two only make sense together.
- Windows build and any public release.
- Spectral / FFT processing in the style of pad-from-harmony effects.
- Presets browser (factory presets may be added late in v1 if cheap).
- Custom GUI artwork: v1 may ship with a minimal or generic interface.
- AU, AAX, CLAP.
- A "Clouds" control that enlarges the space at will (candidate for v2). Changing the line lengths live causes a tape-like pitch glide (sound exploration, round A), so it needs another approach, such as a crossfade between two tanks (round A3) without its artefacts.
- What sets Costalejana apart from a stock reverb such as Ableton's Hybrid Reverb (to define after v1). A product question for the author, starting from the principles in section 4.

## 9. Success criteria (product level)

These are judged by the author. Technical, measurable criteria live in SPEC.md.

- A Volca drone turned into a usable pad in under 30 seconds, touching at most two controls.
- A single guitar chord blooming into a cloud that is pleasant to play over.
- Freeze can be engaged and released without clicks or level jumps.
- No position of any control produces a harsh, painful or runaway sound.
- With all four knobs mapped to a MIDI keyboard, the plugin is fun to perform with.
- After a week of use, the author reaches for it instead of a commercial shimmer at least sometimes.

## 10. Open questions

None blocking. Product definition is closed for v1; anything learned while building comes back here as a change.

### Resolved
- Working title: Costalejana.
- Platform: macOS only, personal use.
- Freeze transition: linked to Space, no toggle.
- Downward intervals and wet low cut: deferred together to v2.
- Wet low end in v1: fixed internal high-pass, no user control.
