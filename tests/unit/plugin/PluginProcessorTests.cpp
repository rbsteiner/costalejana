#include "plugin/PluginProcessor.h"
#include "render/Renderer.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace
{

using costalejana::render::findParameter;

constexpr double sampleRate = 48000.0;
constexpr int blockSize = 512;

// B1 tolerance (SPEC 3.2).
constexpr float dryTolerance = 1e-6f;

// Fills every channel with seeded noise at full scale, different per channel,
// so a swapped or duplicated channel cannot go unnoticed.
void fillWithNoise(juce::AudioBuffer<float>& buffer)
{
    juce::Random random(1234);
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            buffer.setSample(channel, sample, random.nextFloat() * 2.0f - 1.0f);
        }
    }
}

[[nodiscard]] float maxDifference(const juce::AudioBuffer<float>& a, int channelA,
                                  const juce::AudioBuffer<float>& b, int channelB)
{
    float difference = 0.0f;
    for (int sample = 0; sample < a.getNumSamples(); ++sample)
    {
        difference = std::max(
            difference, std::abs(a.getSample(channelA, sample) - b.getSample(channelB, sample)));
    }
    return difference;
}

void prepare(costalejana::PluginProcessor& processor, const juce::AudioChannelSet& input)
{
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(input);
    layout.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(processor.setBusesLayout(layout));

    processor.setRateAndBufferSizeDetails(sampleRate, blockSize);
    processor.prepareToPlay(sampleRate, blockSize);
}

// B1 is defined with Mix at 0 (SPEC 3.2). In slice 0 Mix has no effect yet,
// but setting it keeps the test valid once it does.
void setMixToZero(juce::AudioProcessor& processor)
{
    auto* mix = findParameter(processor, "mix");
    REQUIRE(mix != nullptr);
    mix->setValueNotifyingHost(0.0f);
}

} // namespace

TEST_CASE("P2: reported latency is zero", "[plugin]")
{
    costalejana::PluginProcessor processor;
    prepare(processor, juce::AudioChannelSet::stereo());

    CHECK(processor.getLatencySamples() == 0);
}

TEST_CASE("B1: stereo input passes through untouched", "[plugin]")
{
    costalejana::PluginProcessor processor;
    prepare(processor, juce::AudioChannelSet::stereo());

    juce::AudioBuffer<float> buffer(2, blockSize);
    fillWithNoise(buffer);
    const juce::AudioBuffer<float> input(buffer);
    juce::MidiBuffer midi;
    setMixToZero(processor);

    processor.processBlock(buffer, midi);

    CHECK(maxDifference(buffer, 0, input, 0) <= dryTolerance);
    CHECK(maxDifference(buffer, 1, input, 1) <= dryTolerance);
}

TEST_CASE("B1: mono input reaches both output channels untouched", "[plugin]")
{
    costalejana::PluginProcessor processor;
    prepare(processor, juce::AudioChannelSet::mono());

    // The host fills only channel 0; channel 1 holds unrelated data, which the
    // noise in it stands for.
    juce::AudioBuffer<float> buffer(2, blockSize);
    fillWithNoise(buffer);
    const juce::AudioBuffer<float> input(buffer);
    juce::MidiBuffer midi;
    setMixToZero(processor);

    processor.processBlock(buffer, midi);

    CHECK(maxDifference(buffer, 0, input, 0) <= dryTolerance);
    CHECK(maxDifference(buffer, 1, input, 0) <= dryTolerance);
}

TEST_CASE("B9: only mono or stereo in to stereo out is accepted", "[plugin]")
{
    using Set = juce::AudioChannelSet;
    const auto [input, output, accepted] = GENERATE(
        std::tuple{Set::mono(), Set::stereo(), true},
        std::tuple{Set::stereo(), Set::stereo(), true}, std::tuple{Set::mono(), Set::mono(), false},
        std::tuple{Set::stereo(), Set::mono(), false},
        std::tuple{Set::disabled(), Set::stereo(), false},
        std::tuple{Set::stereo(), Set::disabled(), false},
        std::tuple{Set::create5point1(), Set::stereo(), false},
        std::tuple{Set::stereo(), Set::quadraphonic(), false});
    // JUCE describes a disabled bus as "Discrete #0".
    const auto describe = [](const Set& set)
    { return set.isDisabled() ? juce::String("disabled") : set.getDescription(); };
    INFO("input: " << describe(input) << "; output: " << describe(output));

    costalejana::PluginProcessor processor;
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(input);
    layout.outputBuses.add(output);

    CHECK(processor.checkBusesLayoutSupported(layout) == accepted);
}
