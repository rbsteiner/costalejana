#pragma once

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

// The curve's value at `macroValue`. The breakpoints must be sorted by macro
// value, with no two at the same one. Each breakpoint is hit exactly; outside
// the first and last ones the end value holds. NaN gives the first value.
[[nodiscard]] float evaluate(std::span<const Breakpoint> curve, float macroValue) noexcept;

} // namespace costalejana::macro
