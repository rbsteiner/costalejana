#include "Signals.h"

#include <algorithm>
#include <cmath>

namespace costalejana::render
{

namespace
{

[[nodiscard]] juce::AudioBuffer<float> makeMono(double sampleRate, double seconds)
{
    const auto numSamples = juce::roundToInt(sampleRate * seconds);
    juce::AudioBuffer<float> buffer(1, numSamples);
    buffer.clear();
    return buffer;
}

} // namespace

juce::AudioBuffer<float> silence(double sampleRate, double seconds)
{
    return makeMono(sampleRate, seconds);
}

juce::AudioBuffer<float> impulse(double sampleRate, double seconds)
{
    auto buffer = makeMono(sampleRate, seconds);
    if (buffer.getNumSamples() > 0)
    {
        buffer.setSample(0, 0, 1.0f);
    }
    return buffer;
}

juce::AudioBuffer<float> sine(double sampleRate, double seconds, double frequencyHz)
{
    auto buffer = makeMono(sampleRate, seconds);
    const auto phaseIncrement = juce::MathConstants<double>::twoPi * frequencyHz / sampleRate;
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        buffer.setSample(0, sample, static_cast<float>(std::sin(phaseIncrement * sample)));
    }
    return buffer;
}

juce::AudioBuffer<float> whiteNoise(double sampleRate, double seconds, juce::int64 seed)
{
    auto buffer = makeMono(sampleRate, seconds);
    juce::Random random(seed);
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        buffer.setSample(0, sample, random.nextFloat() * 2.0f - 1.0f);
    }
    return buffer;
}

juce::AudioBuffer<float> fadedIn(juce::AudioBuffer<float> signal, double sampleRate,
                                 double fadeSeconds)
{
    const auto fadeSamples =
        std::min(static_cast<int>(std::lround(fadeSeconds * sampleRate)), signal.getNumSamples());
    for (int sample = 0; sample < fadeSamples; ++sample)
    {
        const auto progress = static_cast<double>(sample) / fadeSamples;
        const auto gain = 0.5 - (0.5 * std::cos(juce::MathConstants<double>::pi * progress));
        for (int channel = 0; channel < signal.getNumChannels(); ++channel)
        {
            signal.setSample(channel, sample,
                             static_cast<float>(gain * signal.getSample(channel, sample)));
        }
    }
    return signal;
}

} // namespace costalejana::render
