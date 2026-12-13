#include "AllocationCounter.h"
#include "plugin/PluginProcessor.h"
#include "render/Renderer.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string>
#include <vector>

// S7 on every toolchain (SPEC 4.5): no heap allocation or deallocation inside
// processBlock. RealtimeSanitizer (rtsan preset) also catches locks and
// blocking calls, which this counter cannot see.

namespace
{

using costalejana::render::findParameter;
using costalejana::render::ParameterValue;

constexpr double sampleRate = 48000.0;
constexpr int maximumBlockSize = 1024;
constexpr int blocksPerCase = 8;

void applyParameters(juce::AudioProcessor& processor, const std::vector<ParameterValue>& values)
{
    for (const auto& [id, value] : values)
    {
        auto* parameter = findParameter(processor, id);
        REQUIRE(parameter != nullptr);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    }
}

[[nodiscard]] std::vector<ParameterValue> allParametersAt(float knobs, float interval, float freeze)
{
    return {
        {.id = "space", .value = knobs},       {.id = "shimmer", .value = knobs},
        {.id = "tone", .value = knobs},        {.id = "mix", .value = knobs},
        {.id = "interval", .value = interval}, {.id = "freeze", .value = freeze},
    };
}

} // namespace

TEST_CASE("S7: processBlock does not allocate or free memory", "[realtime]")
{
    const auto stereoInput = GENERATE(false, true);
    const auto blockSize = GENERATE(1, 32, 512, maximumBlockSize);
    const auto [settingsName, settings] =
        GENERATE(std::pair{std::string("defaults"), std::vector<ParameterValue>{}},
                 std::pair{std::string("all at minimum"), allParametersAt(0.0f, 0.0f, 0.0f)},
                 std::pair{std::string("all at maximum"), allParametersAt(1.0f, 2.0f, 1.0f)});
    INFO("input: " << (stereoInput ? "stereo" : "mono") << "; block size " << blockSize
                   << "; parameters: " << settingsName);

    costalejana::PluginProcessor processor;
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(stereoInput ? juce::AudioChannelSet::stereo()
                                      : juce::AudioChannelSet::mono());
    layout.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(processor.setBusesLayout(layout));
    applyParameters(processor, settings);
    processor.setRateAndBufferSizeDetails(sampleRate, maximumBlockSize);
    processor.prepareToPlay(sampleRate, maximumBlockSize);

    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    juce::Random random(5);

    // The first block after prepareToPlay is included: lazy initialisation
    // tends to allocate there. Parameters move between blocks, as a host
    // automating them would do.
    for (int block = 0; block < blocksPerCase; ++block)
    {
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        {
            for (int sample = 0; sample < blockSize; ++sample)
            {
                buffer.setSample(channel, sample, random.nextFloat() * 2.0f - 1.0f);
            }
        }
        if (block > 0)
        {
            findParameter(processor, "space")->setValueNotifyingHost(random.nextFloat());
        }

        INFO("block " << block);
        const costalejana::test::ScopedAllocationCounter counter;
        processor.processBlock(buffer, midi);
        CHECK(counter.allocations() == 0);
        CHECK(counter.deallocations() == 0);
    }
}
