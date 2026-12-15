#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <optional>
#include <vector>

// Renders audio through the real processor without a host (SPEC 4.3).
namespace costalejana::render
{

// How the input is split into blocks: always the same size, or sizes drawn
// from [1, maximum] by a seeded generator, as hosts with variable block sizes
// do. The same seed always gives the same sequence.
struct BlockSizes
{
    int maximum = 512;
    std::optional<juce::int64> randomSeed;

    [[nodiscard]] static BlockSizes fixed(int size);
    [[nodiscard]] static BlockSizes random(int maximum, juce::int64 seed);
};

// A parameter value as the user sees it (not normalised), set by ID.
struct ParameterValue
{
    juce::String id;
    float value = 0.0f;
};

// A parameter value set during the render, between two blocks: before the
// first block that starts at or after `atSeconds`, as host automation does.
// With variable block sizes the exact sample therefore varies.
struct ParameterChange
{
    double atSeconds = 0.0;
    juce::String id;
    float value = 0.0f;
};

struct RenderSettings
{
    double sampleRate = 48000.0;
    BlockSizes blockSizes;
    std::vector<ParameterValue> parameters;
    // In ascending order of time.
    std::vector<ParameterChange> changes;
};

// Feeds `input` (1 channel: mono in, 2 channels: stereo in) through a new
// processor and returns its stereo output, as long as the input. Parameters
// not listed keep their defaults; `changes` then move them during the render.
// Throws std::invalid_argument, before rendering anything, for an unsupported
// channel count, an unknown parameter ID or changes out of time order.
[[nodiscard]] juce::AudioBuffer<float> renderThroughProcessor(const juce::AudioBuffer<float>& input,
                                                              const RenderSettings& settings);

// The same, through a given freshly constructed processor instead of the
// plugin's. Lets the renderer itself be tested with a processor whose output
// is known.
[[nodiscard]] juce::AudioBuffer<float> renderThroughProcessor(juce::AudioProcessor& processor,
                                                              const juce::AudioBuffer<float>& input,
                                                              const RenderSettings& settings);

// Finds a parameter by ID through the same interface a host uses. Returns
// nullptr when the ID does not exist.
[[nodiscard]] juce::RangedAudioParameter* findParameter(juce::AudioProcessor& processor,
                                                        const juce::String& parameterId);

} // namespace costalejana::render
