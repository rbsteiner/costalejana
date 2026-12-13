#include "State.h"

#include <cmath>
#include <optional>

namespace costalejana::state
{

namespace
{

// Node and attribute names used by juce::AudioProcessorValueTreeState for each
// parameter (see valueType, idPropertyID and valuePropertyID in its header).
constexpr const char* parameterNode = "PARAM";
constexpr const char* idAttribute = "id";
constexpr const char* valueAttribute = "value";

// The whole text must be a single number. juce::String::getDoubleValue would
// read "abc" as 0 and let it through.
[[nodiscard]] std::optional<double> parseNumber(const juce::String& text)
{
    if (text.trim().isEmpty())
    {
        return std::nullopt;
    }

    auto position = text.getCharPointer();
    const auto value = juce::CharacterFunctions::readDoubleValue(position);
    if (!position.findEndOfWhitespace().isEmpty() || !std::isfinite(value))
    {
        return std::nullopt;
    }
    return value;
}

// Within the range and, for stepped parameters (choices and switches), exactly
// on a step.
[[nodiscard]] bool isValidValue(const juce::RangedAudioParameter& parameter, double value)
{
    const auto& range = parameter.getNormalisableRange();
    if (value < range.start || value > range.end)
    {
        return false;
    }
    if (range.interval > 0.0f)
    {
        const auto steps = (value - range.start) / range.interval;
        return juce::exactlyEqual(steps, std::round(steps));
    }
    return true;
}

[[nodiscard]] std::optional<float> readValue(const juce::ValueTree& tree,
                                             const juce::RangedAudioParameter& parameter)
{
    const auto node = tree.getChildWithProperty(idAttribute, parameter.getParameterID());
    if (!node.hasType(parameterNode) || !node.hasProperty(valueAttribute))
    {
        return std::nullopt;
    }

    const auto value = parseNumber(node.getProperty(valueAttribute).toString());
    if (!value.has_value() || !isValidValue(parameter, *value))
    {
        return std::nullopt;
    }
    return static_cast<float>(*value);
}

template <typename Function>
void forEachParameter(juce::AudioProcessor& processor, const Function& function)
{
    for (auto* parameter : processor.getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
        {
            function(*ranged);
        }
    }
}

void resetToDefaults(juce::AudioProcessor& processor)
{
    forEachParameter(processor, [](juce::RangedAudioParameter& parameter)
                     { parameter.setValueNotifyingHost(parameter.getDefaultValue()); });
}

} // namespace

void restore(juce::AudioProcessor& processor, const juce::Identifier& stateType, const void* data,
             int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0 || sizeInBytes > maxSizeInBytes)
    {
        resetToDefaults(processor);
        return;
    }

    const auto xml = juce::AudioProcessor::getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(stateType.toString()))
    {
        resetToDefaults(processor);
        return;
    }

    const auto tree = juce::ValueTree::fromXml(*xml);
    forEachParameter(processor,
                     [&tree](juce::RangedAudioParameter& parameter)
                     {
                         const auto value = readValue(tree, parameter);
                         parameter.setValueNotifyingHost(value.has_value()
                                                             ? parameter.convertTo0to1(*value)
                                                             : parameter.getDefaultValue());
                     });
}

} // namespace costalejana::state
