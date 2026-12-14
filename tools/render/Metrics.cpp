#include "Metrics.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace costalejana::render
{

namespace
{

[[nodiscard]] bool sameShape(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    return a.getNumChannels() == b.getNumChannels() && a.getNumSamples() == b.getNumSamples();
}

// Sum of squares and plain sum of samples [start, start + count) of one
// channel, in double so that long renders do not lose precision. Infinity when
// any sample is not finite.
struct Sums
{
    double squares = 0.0;
    double values = 0.0;
};

[[nodiscard]] Sums sumsOf(const juce::AudioBuffer<float>& buffer, int channel, int start, int count)
{
    Sums sums;
    for (int sample = start; sample < start + count; ++sample)
    {
        const auto value = static_cast<double>(buffer.getSample(channel, sample));
        if (!std::isfinite(value))
        {
            constexpr auto infinity = std::numeric_limits<double>::infinity();
            return {.squares = infinity, .values = infinity};
        }
        sums.squares += value * value;
        sums.values += value;
    }
    return sums;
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

std::vector<float> windowedRms(const juce::AudioBuffer<float>& buffer, int channel,
                               double windowSeconds, double sampleRate)
{
    const auto windowSamples = static_cast<int>(std::lround(windowSeconds * sampleRate));
    if (windowSamples < 1)
    {
        throw std::invalid_argument("RMS window must be at least one sample long");
    }

    const auto numWindows = buffer.getNumSamples() / windowSamples;
    std::vector<float> rms;
    rms.reserve(static_cast<std::size_t>(numWindows));
    for (int window = 0; window < numWindows; ++window)
    {
        const auto sums = sumsOf(buffer, channel, window * windowSamples, windowSamples);
        rms.push_back(static_cast<float>(std::sqrt(sums.squares / windowSamples)));
    }
    return rms;
}

float mean(const juce::AudioBuffer<float>& buffer, int channel)
{
    const auto numSamples = buffer.getNumSamples();
    const auto sums = sumsOf(buffer, channel, 0, numSamples);
    return static_cast<float>(sums.values / numSamples);
}

} // namespace costalejana::render
