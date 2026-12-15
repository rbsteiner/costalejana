#include "FeedbackDelay.h"

#include <cassert>
#include <cmath>

namespace costalejana::dsp
{

void FeedbackDelay::prepare(std::size_t maximumDelaySamples)
{
    line.prepare(maximumDelaySamples);
    delay = maximumDelaySamples;
}

void FeedbackDelay::setDelay(std::size_t delaySamples) noexcept
{
    assert(delaySamples >= 1 && delaySamples <= line.maximumDelay());
    delay = delaySamples;
}

void FeedbackDelay::reset() noexcept
{
    line.reset();
}

bool FeedbackDelay::isPrepared() const noexcept
{
    return line.maximumDelay() > 0;
}

float FeedbackDelay::process(float input, float loopGain) noexcept
{
    // A NaN or Inf written into the loop would recirculate for ever; it
    // enters as silence instead.
    const auto safeInput = std::isfinite(input) ? input : 0.0f;
    const auto delayed = line.read(delay);
    line.write(safeInput + (loopGain * delayed));
    return delayed;
}

} // namespace costalejana::dsp
