#pragma once

#include "DelayLine.h"

#include <cstddef>

namespace costalejana::dsp
{

// A delay line whose output is fed back into its input, scaled by the loop
// gain: a comb filter. Each trip around the loop takes the delay time and
// multiplies the signal by the gain, so an impulse comes out as echoes of
// 1, g, g^2... (SPEC 4.9, slice 1).
//
// prepare() allocates and must not run on the audio thread. Everything else
// is real-time safe.
class FeedbackDelay
{
public:
    // Allocates room for delays of up to `maximumDelaySamples` (at least 1),
    // sets the delay to that maximum and clears the content.
    void prepare(std::size_t maximumDelaySamples);

    // 1 <= delaySamples <= the maximum given to prepare().
    void setDelay(std::size_t delaySamples) noexcept;

    // Clears the content without allocating.
    void reset() noexcept;

    // False until prepare() has run: processing before that is not allowed.
    [[nodiscard]] bool isPrepared() const noexcept;

    // Feeds one input sample and returns the delayed signal: the echoes only,
    // without the input itself. A loop gain below 1 makes the echoes decay.
    // A NaN or infinite input is fed as 0, so it cannot poison the loop.
    [[nodiscard]] float process(float input, float loopGain) noexcept;

private:
    DelayLine line;
    std::size_t delay = 1;
};

} // namespace costalejana::dsp
