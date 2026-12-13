#include "Metrics.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

namespace costalejana::render
{

namespace
{

[[nodiscard]] bool sameShape(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    return a.getNumChannels() == b.getNumChannels() && a.getNumSamples() == b.getNumSamples();
}

} // namespace

bool containsNonFinite(const juce::AudioBuffer<float>& buffer)
{
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            if (!std::isfinite(buffer.getSample(channel, sample)))
            {
                return true;
            }
        }
    }
    return false;
}

float maxAbsoluteDifference(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    jassert(sameShape(a, b));

    float difference = 0.0f;
    for (int channel = 0; channel < a.getNumChannels(); ++channel)
    {
        for (int sample = 0; sample < a.getNumSamples(); ++sample)
        {
            const auto sampleDifference =
                std::abs(a.getSample(channel, sample) - b.getSample(channel, sample));
            // std::max would drop a NaN and hide it.
            if (std::isnan(sampleDifference))
            {
                return std::numeric_limits<float>::infinity();
            }
            difference = std::max(difference, sampleDifference);
        }
    }
    return difference;
}

bool bitIdentical(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (!sameShape(a, b))
    {
        return false;
    }

    for (int channel = 0; channel < a.getNumChannels(); ++channel)
    {
        for (int sample = 0; sample < a.getNumSamples(); ++sample)
        {
            if (std::bit_cast<std::uint32_t>(a.getSample(channel, sample)) !=
                std::bit_cast<std::uint32_t>(b.getSample(channel, sample)))
            {
                return false;
            }
        }
    }
    return true;
}

} // namespace costalejana::render
