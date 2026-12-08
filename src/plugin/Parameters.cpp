#include "Parameters.h"

namespace costalejana::parameters
{

namespace
{

// Shown as whole percentages ("60 %"). The sign is part of the text rather
// than a unit label, so every host displays it the same way. Typing "60" or
// "60 %" in the host sets 0.60.
juce::AudioParameterFloatAttributes percentAttributes()
{
    return juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction(
            [](float value, int /*maximumLength*/)
            { return juce::String(juce::roundToInt(value * 100.0f)) + " %"; })
        .withValueFromStringFunction([](const juce::String& text)
                                     { return text.getFloatValue() / 100.0f; });
}

std::unique_ptr<juce::AudioParameterFloat> makePercent(const char* parameterId,
                                                       const juce::String& name, float defaultValue)
{
    return std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{parameterId}, name,
                                                       juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       defaultValue, percentAttributes());
}

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    return {
        makePercent(id::space, "Space", 0.60f),
        makePercent(id::shimmer, "Shimmer", 0.40f),
        makePercent(id::tone, "Tone", 0.50f),
        makePercent(id::mix, "Mix", 0.35f),
        std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{id::interval}, "Interval",
            juce::StringArray{"Octave", "Fifth", "Octave + Fifth"}, 0),
        std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id::freeze}, "Freeze", false),
    };
}

} // namespace costalejana::parameters
