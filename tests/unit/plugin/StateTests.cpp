#include "plugin/PluginProcessor.h"
#include "plugin/State.h"
#include "render/Renderer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <memory>

// H2 (SPEC 3.4) and the untrusted-state rules in plugin/State.h.

namespace
{

using costalejana::render::findParameter;

struct SavedValue
{
    const char* id;
    const char* value;
};

// Every value differs from its default, so a parameter that silently fell back
// to its default cannot pass for one that was restored.
constexpr std::array nonDefaultValues{
    SavedValue{.id = "space", .value = "0.25"}, SavedValue{.id = "shimmer", .value = "0.75"},
    SavedValue{.id = "tone", .value = "0.1"},   SavedValue{.id = "mix", .value = "0.9"},
    SavedValue{.id = "interval", .value = "2"}, SavedValue{.id = "freeze", .value = "1"},
};

// State as the processor writes it: a "Costalejana" root with one PARAM node
// per parameter.
[[nodiscard]] std::unique_ptr<juce::XmlElement> makeStateXml()
{
    auto xml = std::make_unique<juce::XmlElement>("Costalejana");
    for (const auto& saved : nonDefaultValues)
    {
        auto* node = xml->createNewChildElement("PARAM");
        node->setAttribute("id", saved.id);
        node->setAttribute("value", saved.value);
    }
    return xml;
}

[[nodiscard]] juce::MemoryBlock toBinary(const juce::XmlElement& xml)
{
    juce::MemoryBlock block;
    juce::AudioProcessor::copyXmlToBinary(xml, block);
    return block;
}

void load(juce::AudioProcessor& processor, const juce::MemoryBlock& block)
{
    processor.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
}

[[nodiscard]] float valueOf(juce::AudioProcessor& processor, const char* id)
{
    const auto* parameter = findParameter(processor, id);
    REQUIRE(parameter != nullptr);
    return parameter->convertFrom0to1(parameter->getValue());
}

[[nodiscard]] float defaultOf(juce::AudioProcessor& processor, const char* id)
{
    const auto* parameter = findParameter(processor, id);
    REQUIRE(parameter != nullptr);
    return parameter->convertFrom0to1(parameter->getDefaultValue());
}

void checkAllDefaults(juce::AudioProcessor& processor)
{
    for (const auto& saved : nonDefaultValues)
    {
        INFO("parameter ID: " << saved.id);
        CHECK(valueOf(processor, saved.id) == Catch::Approx(defaultOf(processor, saved.id)));
    }
}

// Every parameter except `skippedId` holds the value from nonDefaultValues.
void checkSavedValues(juce::AudioProcessor& processor, const juce::String& skippedId = {})
{
    for (const auto& saved : nonDefaultValues)
    {
        if (skippedId == saved.id)
        {
            continue;
        }
        INFO("parameter ID: " << saved.id);
        CHECK(valueOf(processor, saved.id) ==
              Catch::Approx(juce::String(saved.value).getFloatValue()));
    }
}

} // namespace

TEST_CASE("H2: saving and reloading restores every user parameter exactly", "[plugin][state]")
{
    costalejana::PluginProcessor original;
    // Values that do not land on round numbers, to catch precision loss in the
    // saved text.
    for (const auto& [id, normalised] : {
             std::pair{"space", 0.123456789f},
             std::pair{"shimmer", 0.987654321f},
             std::pair{"tone", 0.333333333f},
             std::pair{"mix", 0.7f},
             std::pair{"interval", 0.5f},
             std::pair{"freeze", 1.0f},
         })
    {
        auto* parameter = findParameter(original, id);
        REQUIRE(parameter != nullptr);
        parameter->setValueNotifyingHost(normalised);
    }

    juce::MemoryBlock saved;
    original.getStateInformation(saved);
    REQUIRE(saved.getSize() > 0);

    costalejana::PluginProcessor restored;
    load(restored, saved);

    for (const auto* id : {"space", "shimmer", "tone", "mix", "interval", "freeze"})
    {
        INFO("parameter ID: " << id);
        CHECK(juce::exactlyEqual(findParameter(restored, id)->getValue(),
                                 findParameter(original, id)->getValue()));
    }
}

TEST_CASE("A well-formed state restores every value in it", "[plugin][state]")
{
    costalejana::PluginProcessor processor;
    load(processor, toBinary(*makeStateXml()));

    checkSavedValues(processor);
}

TEST_CASE("Unreadable state resets every parameter to its default", "[plugin][state]")
{
    costalejana::PluginProcessor processor;
    const auto valid = toBinary(*makeStateXml());

    SECTION("null data")
    {
        load(processor, valid);
        processor.setStateInformation(nullptr, 100);
        checkAllDefaults(processor);
    }

    SECTION("zero or negative size")
    {
        const auto size = GENERATE(0, -1);
        load(processor, valid);
        processor.setStateInformation(valid.getData(), size);
        checkAllDefaults(processor);
    }

    SECTION("larger than the size limit, even if well formed")
    {
        auto xml = makeStateXml();
        xml->setAttribute("padding",
                          juce::String::repeatedString("x", costalejana::state::maxSizeInBytes));
        const auto oversized = toBinary(*xml);
        REQUIRE(oversized.getSize() > static_cast<size_t>(costalejana::state::maxSizeInBytes));

        load(processor, valid);
        load(processor, oversized);
        checkAllDefaults(processor);
    }

    SECTION("random bytes")
    {
        juce::MemoryBlock garbage(256);
        juce::Random(42).fillBitsRandomly(garbage.getData(), garbage.getSize());

        load(processor, valid);
        load(processor, garbage);
        checkAllDefaults(processor);
    }

    SECTION("valid binary header followed by text that is not XML")
    {
        // copyXmlToBinary writes an 8-byte header (magic number and length)
        // before the text. Keeping the header makes the bytes reach the XML
        // parser.
        auto corrupted = valid;
        constexpr int headerSize = 8;
        const auto textSize = corrupted.getSize() - headerSize;
        const auto notXml = juce::String::repeatedString("<", static_cast<int>(textSize));
        corrupted.copyFrom(notXml.toRawUTF8(), headerSize, textSize);

        load(processor, valid);
        load(processor, corrupted);
        checkAllDefaults(processor);
    }

    SECTION("XML with another root tag")
    {
        auto xml = makeStateXml();
        xml->setTagName("SomeOtherPlugin");

        load(processor, valid);
        load(processor, toBinary(*xml));
        checkAllDefaults(processor);
    }
}

TEST_CASE("An invalid value resets only its own parameter", "[plugin][state]")
{
    const auto bad = GENERATE(
        SavedValue{.id = "space", .value = "nan"}, SavedValue{.id = "space", .value = "inf"},
        SavedValue{.id = "space", .value = "0.5abc"}, SavedValue{.id = "shimmer", .value = "abc"},
        SavedValue{.id = "tone", .value = ""}, SavedValue{.id = "tone", .value = "   "},
        SavedValue{.id = "mix", .value = "1.5"}, SavedValue{.id = "mix", .value = "-0.1"},
        SavedValue{.id = "interval", .value = "1.5"}, SavedValue{.id = "interval", .value = "3"},
        SavedValue{.id = "freeze", .value = "0.5"}, SavedValue{.id = "freeze", .value = "2"});
    INFO("parameter ID: " << bad.id << ", saved value: \"" << bad.value << "\"");

    auto xml = makeStateXml();
    xml->getChildByAttribute("id", bad.id)->setAttribute("value", bad.value);

    costalejana::PluginProcessor processor;
    load(processor, toBinary(*xml));

    CHECK(valueOf(processor, bad.id) == Catch::Approx(defaultOf(processor, bad.id)));
    checkSavedValues(processor, bad.id);
}

TEST_CASE("A missing parameter falls back to its default", "[plugin][state]")
{
    const auto* missing = GENERATE("space", "interval", "freeze");
    INFO("missing parameter ID: " << missing);

    auto xml = makeStateXml();
    xml->removeChildElement(xml->getChildByAttribute("id", missing), true);

    costalejana::PluginProcessor processor;
    load(processor, toBinary(*xml));

    CHECK(valueOf(processor, missing) == Catch::Approx(defaultOf(processor, missing)));
    checkSavedValues(processor, missing);
}

TEST_CASE("Unknown parameters, attributes and nodes are ignored", "[plugin][state]")
{
    auto xml = makeStateXml();
    auto* unknownParameter = xml->createNewChildElement("PARAM");
    unknownParameter->setAttribute("id", "not_a_parameter");
    unknownParameter->setAttribute("value", "0.5");
    xml->createNewChildElement("SomethingElse")->setAttribute("id", "other");
    xml->getChildByAttribute("id", "space")->setAttribute("extra", "ignored");
    xml->setAttribute("version", "99");

    costalejana::PluginProcessor processor;
    load(processor, toBinary(*xml));

    checkSavedValues(processor);
}
