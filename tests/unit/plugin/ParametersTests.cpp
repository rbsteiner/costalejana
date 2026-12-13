#include "plugin/PluginProcessor.h"
#include "render/Renderer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

// The IDs below are written as literals on purpose: they are a public contract
// (SPEC 2.2), so a change to the constants in Parameters.h must fail here.
//
// Parameters are read through juce::RangedAudioParameter, the interface the
// host sees; the concrete JUCE classes keep these members private.

namespace
{

using costalejana::render::findParameter;

struct PercentParameter
{
    const char* id;
    const char* name;
    float defaultValue;
};

[[nodiscard]] float defaultValue(const juce::RangedAudioParameter& parameter)
{
    return parameter.convertFrom0to1(parameter.getDefaultValue());
}

} // namespace

TEST_CASE("The host sees exactly the six user parameters", "[plugin][parameters]")
{
    costalejana::PluginProcessor processor;

    CHECK(processor.getParameters().size() == 6);

    const auto* id = GENERATE("space", "shimmer", "tone", "mix", "interval", "freeze");
    INFO("parameter ID: " << id);
    CHECK(findParameter(processor, id) != nullptr);
}

TEST_CASE("Percentage parameters: name, range and default", "[plugin][parameters]")
{
    const auto expected = GENERATE(
        PercentParameter{"space", "Space", 0.60f}, PercentParameter{"shimmer", "Shimmer", 0.40f},
        PercentParameter{"tone", "Tone", 0.50f}, PercentParameter{"mix", "Mix", 0.35f});
    INFO("parameter ID: " << expected.id);

    costalejana::PluginProcessor processor;
    const auto* parameter = findParameter(processor, expected.id);
    REQUIRE(dynamic_cast<const juce::AudioParameterFloat*>(parameter) != nullptr);

    CHECK(parameter->getName(64) == expected.name);
    CHECK(parameter->getNormalisableRange().start == Catch::Approx(0.0f));
    CHECK(parameter->getNormalisableRange().end == Catch::Approx(1.0f));
    CHECK(defaultValue(*parameter) == Catch::Approx(expected.defaultValue));
}

TEST_CASE("Percentage parameters: shown as whole percentages", "[plugin][parameters]")
{
    const auto* id = GENERATE("space", "shimmer", "tone", "mix");
    INFO("parameter ID: " << id);

    costalejana::PluginProcessor processor;
    const auto* parameter = findParameter(processor, id);
    REQUIRE(parameter != nullptr);

    // Text typed in the host maps back to the value, with or without the sign.
    CHECK(parameter->getText(0.0f, 64) == "0 %");
    CHECK(parameter->getText(0.6f, 64) == "60 %");
    CHECK(parameter->getText(1.0f, 64) == "100 %");
    CHECK(parameter->getValueForText("60 %") == Catch::Approx(0.6f));
    CHECK(parameter->getValueForText("60") == Catch::Approx(0.6f));
}

TEST_CASE("Interval: choices in order, Octave by default", "[plugin][parameters]")
{
    costalejana::PluginProcessor processor;
    const auto* parameter = findParameter(processor, "interval");
    const auto* interval = dynamic_cast<const juce::AudioParameterChoice*>(parameter);
    REQUIRE(interval != nullptr);

    CHECK(parameter->getName(64) == "Interval");
    CHECK(interval->choices == juce::StringArray{"Octave", "Fifth", "Octave + Fifth"});
    CHECK(defaultValue(*parameter) == Catch::Approx(0.0f));
}

TEST_CASE("Freeze: off by default, shown as Off and On", "[plugin][parameters]")
{
    costalejana::PluginProcessor processor;
    const auto* parameter = findParameter(processor, "freeze");
    REQUIRE(dynamic_cast<const juce::AudioParameterBool*>(parameter) != nullptr);

    CHECK(parameter->getName(64) == "Freeze");
    CHECK(parameter->getDefaultValue() == Catch::Approx(0.0f));
    CHECK(parameter->getText(0.0f, 64) == "Off");
    CHECK(parameter->getText(1.0f, 64) == "On");
}
