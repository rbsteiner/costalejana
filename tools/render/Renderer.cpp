#include "Renderer.h"

#include "plugin/PluginProcessor.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <tuple>

namespace costalejana::render
{

namespace
{

[[nodiscard]] juce::AudioChannelSet inputLayoutFor(int numChannels)
{
    switch (numChannels)
    {
    case 1:
        return juce::AudioChannelSet::mono();
    case 2:
        return juce::AudioChannelSet::stereo();
    default:
        throw std::invalid_argument("render input must have 1 or 2 channels");
    }
}

[[nodiscard]] juce::RangedAudioParameter& existingParameter(juce::AudioProcessor& processor,
                                                            const juce::String& id)
{
    auto* parameter = findParameter(processor, id);
    if (parameter == nullptr)
    {
        throw std::invalid_argument(("unknown parameter ID: " + id).toStdString());
    }
    return *parameter;
}

void applyParameter(juce::AudioProcessor& processor, const juce::String& id, float value)
{
    auto& parameter = existingParameter(processor, id);
    parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
}

// Rejects a bad change before the render starts, not halfway through it, and
// even when it falls after the end of the input and would never be applied.
void validateChanges(juce::AudioProcessor& processor, const std::vector<ParameterChange>& changes)
{
    for (const auto& change : changes)
    {
        std::ignore = existingParameter(processor, change.id);
    }
    const auto byTime = [](const ParameterChange& a, const ParameterChange& b)
    { return a.atSeconds < b.atSeconds; };
    if (!std::ranges::is_sorted(changes, byTime))
    {
        throw std::invalid_argument("parameter changes must be in ascending time order");
    }
}

} // namespace

BlockSizes BlockSizes::fixed(int size)
{
    return {.maximum = size, .randomSeed = std::nullopt};
}

BlockSizes BlockSizes::random(int maximum, juce::int64 seed)
{
    return {.maximum = maximum, .randomSeed = seed};
}

juce::AudioBuffer<float> renderThroughProcessor(const juce::AudioBuffer<float>& input,
                                                const RenderSettings& settings)
{
    PluginProcessor processor;
    return renderThroughProcessor(processor, input, settings);
}

juce::AudioBuffer<float> renderThroughProcessor(juce::AudioProcessor& processor,
                                                const juce::AudioBuffer<float>& input,
                                                const RenderSettings& settings)
{

    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(inputLayoutFor(input.getNumChannels()));
    layout.outputBuses.add(juce::AudioChannelSet::stereo());
    if (!processor.setBusesLayout(layout))
    {
        throw std::invalid_argument("processor rejected the bus layout");
    }

    for (const auto& [id, value] : settings.parameters)
    {
        applyParameter(processor, id, value);
    }
    validateChanges(processor, settings.changes);

    const auto maximumBlockSize = settings.blockSizes.maximum;
    processor.setRateAndBufferSizeDetails(settings.sampleRate, maximumBlockSize);
    processor.prepareToPlay(settings.sampleRate, maximumBlockSize);

    // The processor works in place, as in a host: the output buffer starts as
    // the input. With mono input, channel 1 starts silent; the host gives no
    // input there.
    const auto numSamples = input.getNumSamples();
    juce::AudioBuffer<float> output(2, numSamples);
    output.clear();
    for (int channel = 0; channel < input.getNumChannels(); ++channel)
    {
        output.copyFrom(channel, 0, input, channel, 0, numSamples);
    }

    std::optional<juce::Random> random;
    if (settings.blockSizes.randomSeed.has_value())
    {
        random.emplace(*settings.blockSizes.randomSeed);
    }

    auto nextChange = settings.changes.begin();
    juce::MidiBuffer midi;
    for (int start = 0; start < numSamples;)
    {
        for (; nextChange != settings.changes.end() &&
               std::lround(nextChange->atSeconds * settings.sampleRate) <= start;
             ++nextChange)
        {
            applyParameter(processor, nextChange->id, nextChange->value);
        }

        const auto nextSize =
            random.has_value() ? random->nextInt({1, maximumBlockSize + 1}) : maximumBlockSize;
        const auto blockSize = std::min(nextSize, numSamples - start);

        juce::AudioBuffer<float> block(output.getArrayOfWritePointers(), output.getNumChannels(),
                                       start, blockSize);
        processor.processBlock(block, midi);
        midi.clear();
        start += blockSize;
    }

    processor.releaseResources();
    return output;
}

juce::RangedAudioParameter* findParameter(juce::AudioProcessor& processor,
                                          const juce::String& parameterId)
{
    for (auto* parameter : processor.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
        if (ranged != nullptr && ranged->getParameterID() == parameterId)
        {
            return ranged;
        }
    }
    return nullptr;
}

} // namespace costalejana::render
