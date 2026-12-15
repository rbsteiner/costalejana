#include "dsp/LoopGain.h"
#include "plugin/MacroCurves.h"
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

// B1 is defined with Mix at 0 (SPEC 3.2). Set before prepare, as a host
// restoring a session does: set later, Mix would ramp down from its default
// over the smoothing time and let wet signal into the first block.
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
    setMixToZero(processor);
    prepare(processor, juce::AudioChannelSet::stereo());

    juce::AudioBuffer<float> buffer(2, blockSize);
    fillWithNoise(buffer);
    const juce::AudioBuffer<float> input(buffer);
    juce::MidiBuffer midi;

    processor.processBlock(buffer, midi);

    CHECK(maxDifference(buffer, 0, input, 0) <= dryTolerance);
    CHECK(maxDifference(buffer, 1, input, 1) <= dryTolerance);
}

TEST_CASE("B1: mono input reaches both output channels untouched", "[plugin]")
{
    costalejana::PluginProcessor processor;
    setMixToZero(processor);
    prepare(processor, juce::AudioChannelSet::mono());

    // The host fills only channel 0; channel 1 holds unrelated data, which the
    // noise in it stands for.
    juce::AudioBuffer<float> buffer(2, blockSize);
    fillWithNoise(buffer);
    const juce::AudioBuffer<float> input(buffer);
    juce::MidiBuffer midi;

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

namespace
{

// Slice 1 loop length (PROCESS.md, slice 1 plan decisions).
constexpr double loopSeconds = 0.097;

// Impulse height: low enough that every echo stays below the wet limiter's
// knee (-6 dBFS), where the limiter passes the signal untouched. These tests
// measure the loop, not the limiter.
constexpr float impulse = 0.25f;

// Renders a stereo impulse with Mix at 1 (wet only): its first echo lands one
// loop after the impulse, its second one loop later at loop gain g.
[[nodiscard]] juce::AudioBuffer<float> wetImpulseResponse(double rate, float left, float right,
                                                          float spaceValue)
{
    const auto length = static_cast<int>(std::lround(3.0 * loopSeconds * rate));
    juce::AudioBuffer<float> input(2, length);
    input.clear();
    input.setSample(0, 0, left);
    input.setSample(1, 0, right);
    return costalejana::render::renderThroughProcessor(
        input,
        {
            .sampleRate = rate,
            .blockSizes = costalejana::render::BlockSizes::fixed(blockSize),
            .parameters = {{.id = "mix", .value = 1.0f}, {.id = "space", .value = spaceValue}},
            .changes = {},
        });
}

[[nodiscard]] int loopSamples(double rate)
{
    return static_cast<int>(std::lround(loopSeconds * rate));
}

} // namespace

TEST_CASE("Wet path: the first echo comes one 97 ms loop after the input at every rate", "[plugin]")
{
    const auto rate = GENERATE(44100.0, 48000.0, 96000.0);
    INFO("sample rate " << rate);

    const auto output = wetImpulseResponse(rate, impulse, impulse, 0.5f);
    const auto echoAt = loopSamples(rate);

    for (int channel = 0; channel < 2; ++channel)
    {
        INFO("channel " << channel);
        for (int sample = 0; sample < echoAt; ++sample)
        {
            REQUIRE(std::abs(output.getSample(channel, sample)) <= 0.0f);
        }
        CHECK(std::abs(output.getSample(channel, echoAt) - impulse) <= dryTolerance);
    }
}

TEST_CASE("Wet path: each trip around the loop applies the gain Space asks for", "[plugin]")
{
    const auto spaceValue = GENERATE(0.0f, 0.5f, 1.0f);
    INFO("space " << spaceValue);

    const auto output = wetImpulseResponse(sampleRate, impulse, impulse, spaceValue);
    const auto expectedGain = costalejana::dsp::loopGainForDecay(
        static_cast<float>(loopSeconds),
        costalejana::macro::evaluate(costalejana::macro::spaceToDecaySeconds, spaceValue));

    CHECK(std::abs(output.getSample(0, 2 * loopSamples(sampleRate)) - (impulse * expectedGain)) <=
          dryTolerance);
}

TEST_CASE("Wet path: stereo input is summed to mono and the wet reaches both channels", "[plugin]")
{
    // Only the left channel has input: (L + R) * 0.5 halves it, and both
    // outputs carry that same mono wet signal.
    const auto output = wetImpulseResponse(sampleRate, impulse, 0.0f, 0.5f);
    const auto echoAt = loopSamples(sampleRate);

    CHECK(std::abs(output.getSample(0, echoAt) - (impulse * 0.5f)) <= dryTolerance);
    CHECK(std::abs(output.getSample(1, echoAt) - (impulse * 0.5f)) <= dryTolerance);
}

TEST_CASE("Wet path: the reported tail is twice the RT60 Space asks for", "[plugin]")
{
    const auto spaceValue = GENERATE(0.0f, 0.3f, 1.0f);
    INFO("space " << spaceValue);

    costalejana::PluginProcessor processor;
    auto* space = findParameter(processor, "space");
    REQUIRE(space != nullptr);
    space->setValueNotifyingHost(spaceValue);

    const auto expected = 2.0 * static_cast<double>(costalejana::macro::evaluate(
                                    costalejana::macro::spaceToDecaySeconds, spaceValue));
    CHECK(std::abs(processor.getTailLengthSeconds() - expected) <= 1e-6);
}

TEST_CASE("A host that skips prepareToPlay gets its audio back untouched", "[plugin]")
{
    costalejana::PluginProcessor processor;
    juce::AudioBuffer<float> buffer(2, blockSize);
    fillWithNoise(buffer);
    const juce::AudioBuffer<float> input(buffer);
    juce::MidiBuffer midi;

    processor.processBlock(buffer, midi);

    CHECK(maxDifference(buffer, 0, input, 0) <= 0.0f);
    CHECK(maxDifference(buffer, 1, input, 1) <= 0.0f);
}

TEST_CASE("A one-channel buffer against the stereo layout comes back untouched", "[plugin]")
{
    costalejana::PluginProcessor processor;
    prepare(processor, juce::AudioChannelSet::stereo());
    juce::AudioBuffer<float> buffer(1, blockSize);
    fillWithNoise(buffer);
    const juce::AudioBuffer<float> input(buffer);
    juce::MidiBuffer midi;

    processor.processBlock(buffer, midi);

    CHECK(maxDifference(buffer, 0, input, 0) <= 0.0f);
}
