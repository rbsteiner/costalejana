#pragma once

#include <algorithm>
#include <cmath>

// Soft limiter on the wet output (SPEC 1.3, S2). Memoryless, so it adds no
// latency and does not depend on block sizes: below the knee it passes the
// signal untouched; above it the level bends smoothly towards the ceiling and
// never crosses it. It sits outside the feedback loop, so a runaway still
// grows inside the loop and S3 can see it (PROCESS.md, slice 1 plan
// decisions).
namespace costalejana::dsp::softLimiter
{

// -6 dBFS (indicative, to be checked by ear).
inline constexpr float knee = 0.501187234f;

// -0.1 dBFS (SPEC 1.3).
inline constexpr float ceiling = 0.988553095f;

[[nodiscard]] inline float process(float sample) noexcept
{
    const auto magnitude = std::abs(sample);
    // Written so that NaN also takes this branch and is returned as is.
    if (!(magnitude > knee))
    {
        return sample;
    }
    // tanh has slope 1 at 0 and tends to 1, so the curve leaves the knee with
    // slope 1 (no corner) and approaches the ceiling. With today's constants
    // knee + room rounds to exactly the ceiling, so the min never acts; it
    // guards a retuned knee whose sum might round one ulp above it.
    const auto room = ceiling - knee;
    const auto limited = std::min(knee + (room * std::tanh((magnitude - knee) / room)), ceiling);
    // Odd symmetry: negative peaks are treated like positive ones, so the
    // limiter adds no DC.
    return std::copysign(limited, sample);
}

} // namespace costalejana::dsp::softLimiter
