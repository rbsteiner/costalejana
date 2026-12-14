#pragma once

#include <cassert>
#include <cmath>

namespace costalejana::dsp
{

// Gain applied on every trip around a feedback loop of length `loopSeconds`
// so that the signal falls by 60 dB in `rt60Seconds` (SPEC 2.3: decay is set
// as RT60, not as a raw gain). After rt60 / loop trips the gains multiply to
// 10^(-60/20) = 10^-3, so each trip contributes 10^(-3 * loop / rt60).
// Both times must be positive. The result is in (0, 1): the loop always
// decays.
[[nodiscard]] inline float loopGainForDecay(float loopSeconds, float rt60Seconds) noexcept
{
    assert(loopSeconds > 0.0f && rt60Seconds > 0.0f);
    return std::pow(10.0f, -3.0f * loopSeconds / rt60Seconds);
}

} // namespace costalejana::dsp
