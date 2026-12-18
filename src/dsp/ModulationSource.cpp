#include "ModulationSource.h"

#include <cassert>
#include <cmath>
#include <numbers>

namespace costalejana::dsp
{

void ModulationSource::prepare(double sampleRate, float rateHz, std::uint32_t newSeed)
{
    assert(sampleRate > 0.0 && rateHz > 0.0f && newSeed != 0);
    segmentSamples = static_cast<float>(sampleRate / static_cast<double>(rateHz));
    seed = newSeed;
    reset();
}

void ModulationSource::reset() noexcept
{
    state = seed;
    position = 0.0f;
    from = 0.0f;
    to = randomTarget();
}

float ModulationSource::next() noexcept
{
    // Raised cosine from `from` (t = 0) to `to` (t = 1). Its steepest point,
    // in the middle, moves (to - from) * pi / 2 per segment; with targets in
    // [-1, 1] that is at most pi per segment, pi * rate / sampleRate per
    // sample.
    const auto t = position / segmentSamples;
    const auto shape = 0.5f - (0.5f * std::cos(std::numbers::pi_v<float> * t));
    const auto value = from + ((to - from) * shape);

    position += 1.0f;
    if (position >= segmentSamples)
    {
        position -= segmentSamples;
        from = to;
        to = randomTarget();
    }
    return value;
}

float ModulationSource::randomTarget() noexcept
{
    // xorshift32 (Marsaglia, 2003): three shifts and xors give a full-period
    // sequence of non-zero 32-bit values.
    state ^= state << 13U;
    state ^= state >> 17U;
    state ^= state << 5U;
    // The top 24 bits fit a float exactly: a fraction in [0, 1), then
    // stretched to [-1, 1).
    constexpr float twoToThe24 = 16777216.0f;
    const auto fraction = static_cast<float>(state >> 8U) / twoToThe24;
    return (2.0f * fraction) - 1.0f;
}

} // namespace costalejana::dsp
