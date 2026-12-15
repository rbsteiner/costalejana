#include "render/Renderer.h"
#include "render/Signals.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <memory>
#include <stdexcept>
#include <utility>

// The renderer's parameter changes over time (needed for B6), tested before
// the render tests rely on them.

namespace
{

using costalejana::render::BlockSizes;
using costalejana::render::ParameterChange;
using costalejana::render::RenderSettings;
using costalejana::render::renderThroughProcessor;

constexpr double sampleRate = 48000.0;
constexpr int blockSize = 512;

// A change asked for at sample 1000 lands on the next block boundary, 1024.
constexpr int requestedSample = 1000;
constexpr int boundarySample = 2 * blockSize;

// A processor whose every output sample is the current value of its one
// parameter, so the output shows exactly when a change took effect. The ID is
// the plugin's, so the same settings work with both processors.
class ParameterEcho final : public juce::AudioProcessor
{
public:
    ParameterEcho()
        : juce::AudioProcessor(BusesProperties()
                                   .withInput("Input", juce::AudioChannelSet::stereo())
                                   .withOutput("Output", juce::AudioChannelSet::stereo()))
    {
        auto parameter = std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"mix", 1},
                                                                     "Mix", 0.0f, 1.0f, 0.0f);
        mix = parameter.get();
        juce::AudioProcessorParameterGroup tree;
        tree.addChild(std::move(parameter));
        setParameterTree(std::move(tree));
    }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& /*midi*/) override
    {
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        {
            juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), mix->get(),
                                              buffer.getNumSamples());
        }
    }

    void prepareToPlay(double /*sampleRate*/, int /*maximumBlockSize*/) override {}
    void releaseResources() override {}
    const juce::String getName() const override { return "ParameterEcho"; }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int /*index*/) override {}
    const juce::String getProgramName(int /*index*/) override { return {}; }
    void changeProgramName(int /*index*/, const juce::String& /*name*/) override {}
    void getStateInformation(juce::MemoryBlock& /*destData*/) override {}
    void setStateInformation(const void* /*data*/, int /*sizeInBytes*/) override {}

private:
    juce::AudioParameterFloat* mix = nullptr; // owned by the parameter tree
};

[[nodiscard]] RenderSettings fixedBlocks()
{
    return {
        .sampleRate = sampleRate,
        .blockSizes = BlockSizes::fixed(blockSize),
        .parameters = {{.id = "mix", .value = 0.0f}},
        .changes = {},
    };
}

// True when every sample of both channels in [start, end) equals `value`.
[[nodiscard]] bool holdsBetween(const juce::AudioBuffer<float>& buffer, int start, int end,
                                float value)
{
    for (int channel = 0; channel < 2; ++channel)
    {
        for (int sample = start; sample < end; ++sample)
        {
            if (std::abs(buffer.getSample(channel, sample) - value) > 0.0f)
            {
                return false;
            }
        }
    }
    return true;
}

} // namespace

TEST_CASE("Renderer: a change takes effect at the first block boundary after its time",
          "[unit][render]")
{
    auto settings = fixedBlocks();
    settings.changes = {{.atSeconds = requestedSample / sampleRate, .id = "mix", .value = 1.0f}};
    ParameterEcho processor;

    const auto output =
        renderThroughProcessor(processor, costalejana::render::silence(sampleRate, 0.1), settings);

    CHECK(holdsBetween(output, 0, boundarySample, 0.0f));
    CHECK(holdsBetween(output, boundarySample, output.getNumSamples(), 1.0f));
}

TEST_CASE("Renderer: changes out of time order are rejected", "[unit][render]")
{
    auto settings = fixedBlocks();
    settings.changes = {
        {.atSeconds = 0.05, .id = "mix", .value = 1.0f},
        {.atSeconds = 0.01, .id = "mix", .value = 0.0f},
    };

    CHECK_THROWS_AS(renderThroughProcessor(costalejana::render::silence(sampleRate, 0.1), settings),
                    std::invalid_argument);
}

TEST_CASE("Renderer: a change with an unknown ID is rejected even after the end", "[unit][render]")
{
    auto settings = fixedBlocks();
    settings.changes = {{.atSeconds = 10.0, .id = "nope", .value = 1.0f}};

    CHECK_THROWS_AS(renderThroughProcessor(costalejana::render::silence(sampleRate, 0.1), settings),
                    std::invalid_argument);
}
