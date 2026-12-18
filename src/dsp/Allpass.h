#pragma once

#include "DelayLine.h"

#include <cstddef>

namespace costalejana::dsp
{

// Schroeder allpass filter: a delay with feedback and feedforward of the same
// gain, so every frequency passes at the same level and only the timing is
// smeared. Each trip around the delay comes out scaled by the gain, which
// turns one click into a short, dense burst (pre-diffusion, SPEC 1.3).
//
// In web terms: it changes when things arrive, never how loud they are.
//
// prepare() allocates and must not run on the audio thread. Everything else
// is real-time safe.
class Allpass
{
public:
    // Allocates the delay (at least 1 sample) and clears the content.
    void prepare(std::size_t delaySamples);

    // Clears the content without allocating.
    void reset() noexcept;

    // One sample through the filter. The gain must lie in (-1, 1), or the
    // feedback would not decay.
    [[nodiscard]] float process(float input, float gain) noexcept;

private:
    DelayLine line;
};

} // namespace costalejana::dsp
