#include "DelayLine.h"

#include <algorithm>
#include <cassert>

namespace costalejana::dsp
{

void DelayLine::prepare(std::size_t maximumDelaySamples)
{
    assert(maximumDelaySamples >= 1);
    buffer.assign(maximumDelaySamples, 0.0f);
    writeIndex = 0;
}

void DelayLine::reset() noexcept
{
    std::ranges::fill(buffer, 0.0f);
    writeIndex = 0;
}

void DelayLine::write(float sample) noexcept
{
    buffer[writeIndex] = sample;
    writeIndex = (writeIndex + 1) % buffer.size();
}

float DelayLine::read(std::size_t delaySamples) const noexcept
{
    assert(delaySamples >= 1 && delaySamples <= buffer.size());
    // Adding the size before subtracting keeps the unsigned index from
    // wrapping below zero.
    return buffer[(writeIndex + buffer.size() - delaySamples) % buffer.size()];
}

float DelayLine::readInterpolated(float delaySamples) const noexcept
{
    assert(delaySamples >= 1.0f && delaySamples <= static_cast<float>(buffer.size()) - 1.0f);
    // The delay is positive, so the cast truncates to its whole part.
    const auto whole = static_cast<std::size_t>(delaySamples);
    const auto fraction = delaySamples - static_cast<float>(whole);
    const auto nearer = read(whole);
    const auto further = read(whole + 1);
    return nearer + (fraction * (further - nearer));
}

std::size_t DelayLine::maximumDelay() const noexcept
{
    return buffer.size();
}

} // namespace costalejana::dsp
