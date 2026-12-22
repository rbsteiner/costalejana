#pragma once

#include "../dsp/FdnTank.h"

#include <algorithm>
#include <array>
#include <span>

// Macro curves (SPEC 2.4): how each user macro drives the internal parameters.
// Curves are data, not code: each one is a table of breakpoints, interpolated
// linearly between them. Tuning a macro means editing a table here, never the
// DSP code. Values are the indicative starting points until the tuning
// sessions (SPEC 2.6) replace them.
namespace costalejana::macro
{

struct Breakpoint
{
    float macro = 0.0f; // user parameter value, 0 to 1
    float value = 0.0f; // internal parameter value, in its own unit
};

// Space to int_decay, the reverb RT60 in seconds. The comments give the
// intent of each anchor point (SPEC 2.6).
inline constexpr std::array spaceToDecaySeconds{
    Breakpoint{.macro = 0.00f, .value = 0.8f},  // small room, barely a tail
    Breakpoint{.macro = 0.25f, .value = 2.5f},  // medium room
    Breakpoint{.macro = 0.50f, .value = 6.0f},  // large hall, long tail
    Breakpoint{.macro = 0.75f, .value = 15.0f}, // huge space, tail over 10 s
    Breakpoint{.macro = 1.00f, .value = 60.0f}, // endless, almost frozen
};

// The loop gain is derived from this RT60 (dsp::loopGainForDecay): a value of
// zero or less would give a gain of 1 or more, a loop that never decays. The
// limiter sits outside the loop and would not stop it.
static_assert(std::ranges::all_of(spaceToDecaySeconds,
                                  [](const Breakpoint& point) { return point.value > 0.0f; }),
              "every RT60 in spaceToDecaySeconds must be positive");

// Space to int_size, the factor that scales the FDN line lengths (SPEC 1.3).
inline constexpr std::array spaceToSize{
    Breakpoint{.macro = 0.00f, .value = 0.15f}, // lines of about 15 to 45 ms
    Breakpoint{.macro = 0.25f, .value = 0.35f},
    Breakpoint{.macro = 0.50f, .value = 0.55f},
    Breakpoint{.macro = 0.75f, .value = 0.80f},
    Breakpoint{.macro = 1.00f, .value = 1.00f}, // lines of 100 to 300 ms
};

// The tank cannot shrink its lines below its minimum size (the int_size
// range of SPEC 2.3) or stretch them beyond their full size.
static_assert(std::ranges::all_of(
                  spaceToSize, [](const Breakpoint& point)
                  { return point.value >= dsp::FdnTank::minimumSize && point.value <= 1.0f; }),
              "every size in spaceToSize must lie in [FdnTank::minimumSize, 1]");

// Space to int_diffusion, the gain of the pre-diffusion allpass filters.
inline constexpr std::array spaceToDiffusion{
    Breakpoint{.macro = 0.00f, .value = 0.45f}, // transients softened
    Breakpoint{.macro = 0.25f, .value = 0.55f},
    Breakpoint{.macro = 0.50f, .value = 0.65f},
    Breakpoint{.macro = 0.75f, .value = 0.70f},
    Breakpoint{.macro = 1.00f, .value = 0.75f}, // transients fully smeared
};

// An allpass gain of 1 or more never decays; 0 or less is not diffusion.
static_assert(std::ranges::all_of(spaceToDiffusion, [](const Breakpoint& point)
                                  { return point.value > 0.0f && point.value < 1.0f; }),
              "every diffusion in spaceToDiffusion must lie in (0, 1)");

// Space to int_mod_depth, in ms: how far the modulated FDN lines wander.
inline constexpr std::array spaceToModulationDepthMs{
    Breakpoint{.macro = 0.00f, .value = 0.1f}, // barely any movement
    Breakpoint{.macro = 0.25f, .value = 0.3f},
    Breakpoint{.macro = 0.50f, .value = 0.6f},
    Breakpoint{.macro = 0.75f, .value = 1.0f},
    Breakpoint{.macro = 1.00f, .value = 1.5f}, // still only a few cents
};

// The tank holds room for the top of the int_mod_depth range (SPEC 2.3).
inline constexpr float deepestModulationMs = 2.0f;
static_assert(
    std::ranges::all_of(spaceToModulationDepthMs, [](const Breakpoint& point)
                        { return point.value >= 0.0f && point.value <= deepestModulationMs; }),
    "every depth in spaceToModulationDepthMs must lie in [0, 2] ms");

// Shimmer to int_shimmer_amount: the share of shifted signal in the line that
// carries the shimmer path (SPEC 1.3). Two thirds of the first curve: more
// shimmer sounded metallic and detached from the reverb (sound exploration,
// 2026-12-22).
inline constexpr std::array shimmerToAmount{
    Breakpoint{.macro = 0.00f, .value = 0.0f},   // no shimmer at all
    Breakpoint{.macro = 0.25f, .value = 0.067f}, // a hint of an octave in the tail
    Breakpoint{.macro = 0.50f, .value = 0.2f},   // clear, still below the reverb
    Breakpoint{.macro = 0.75f, .value = 0.333f}, // clearly felt, still under the reverb
    Breakpoint{.macro = 1.00f, .value = 0.533f}, // most shimmer, still blended
};

// Above 1 the crossfade would amplify the line inside the loop.
static_assert(std::ranges::all_of(shimmerToAmount, [](const Breakpoint& point)
                                  { return point.value >= 0.0f && point.value <= 1.0f; }),
              "every amount in shimmerToAmount must lie in [0, 1]");

// Tone to int_tilt_lowcut and int_tilt_highcut, in Hz. Both cutoffs rise
// together: a dark Tone keeps the lows and cuts the highs, a bright one the
// reverse.
inline constexpr std::array toneToLowCutHz{
    Breakpoint{.macro = 0.00f, .value = 20.0f}, // very dark, muffled
    Breakpoint{.macro = 0.25f, .value = 40.0f},
    Breakpoint{.macro = 0.50f, .value = 80.0f}, // neutral
    Breakpoint{.macro = 0.75f, .value = 180.0f},
    Breakpoint{.macro = 1.00f, .value = 400.0f}, // very bright, airy
};
inline constexpr std::array toneToHighCutHz{
    Breakpoint{.macro = 0.00f, .value = 1500.0f}, // very dark, muffled
    Breakpoint{.macro = 0.25f, .value = 4000.0f},
    Breakpoint{.macro = 0.50f, .value = 8000.0f}, // neutral
    Breakpoint{.macro = 0.75f, .value = 12000.0f},
    Breakpoint{.macro = 1.00f, .value = 16000.0f}, // very bright, airy
};

// The filters need a positive cutoff (dsp::OnePoleFilter).
static_assert(std::ranges::all_of(toneToLowCutHz,
                                  [](const Breakpoint& point) { return point.value > 0.0f; }) &&
                  std::ranges::all_of(toneToHighCutHz,
                                      [](const Breakpoint& point) { return point.value > 0.0f; }),
              "every cutoff in toneToLowCutHz and toneToHighCutHz must be positive");

// Fixed internal values (SPEC 2.4): not driven by any macro in v1, tuned once
// by ear.
inline constexpr float modulationRateHz = 0.3f;    // int_mod_rate
inline constexpr float grainMs = 80.0f;            // int_grain_size
inline constexpr float fixedHighPassHz = 100.0f;   // int_hpf
inline constexpr float loopSaturationDrive = 0.3f; // int_saturation_drive

static_assert(fixedHighPassHz > 0.0f, "the fixed high-pass needs a positive cutoff");
static_assert(loopSaturationDrive >= 0.0f && loopSaturationDrive <= 1.0f,
              "dsp::loopSaturation takes a drive in [0, 1]");

// The curve's value at `macroValue`. The breakpoints must be sorted by macro
// value, with no two at the same one. Each breakpoint is hit exactly; outside
// the first and last ones the end value holds. NaN gives the first value.
[[nodiscard]] float evaluate(std::span<const Breakpoint> curve, float macroValue) noexcept;

} // namespace costalejana::macro
