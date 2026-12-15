#include "FeedbackDelay.h"

#include <cassert>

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

float FeedbackDelay::process(float input, float loopGain) noexcept
{
    const auto delayed = line.read(delay);
    line.write(input + (loopGain * delayed));
    return delayed;
}

} // namespace costalejana::dsp
