#include "plugin/MacroCurves.h"
#include "plugin/PluginProcessor.h"
#include "render/Renderer.h"
#include "render/Signals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#include <utility>
#include <vector>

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

// Length of line 0 of the tank at size 1 (SPEC 1.3), the shortest line and one
// that is not modulated. The tank runs at a fixed size below 1 (D8): scale by
// macro::tankSize for the length it really has. No wet signal can come out
// before it has gone through that line once.
constexpr double shortestLineMs = 99.9792;

// Impulse height: low enough that the wet stays below the limiter's knee
// (-6 dBFS), where the limiter passes the signal untouched. These tests
// measure the tank, not the limiter.
constexpr float impulse = 0.25f;

// Renders a stereo impulse of `seconds` with Mix at 1 (wet only).
[[nodiscard]] juce::AudioBuffer<float> wetImpulseResponse(double rate, float left, float right,
                                                          float spaceValue, double seconds)
{
    const auto length = static_cast<int>(std::lround(seconds * rate));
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

[[nodiscard]] double energyBetween(const juce::AudioBuffer<float>& buffer, int channel, int start,
                                   int end)
{
    double energy = 0.0;
    for (int sample = start; sample < end; ++sample)
    {
        const auto value = static_cast<double>(buffer.getSample(channel, sample));
        energy += value * value;
    }
    return energy;
}

} // namespace

TEST_CASE("Wet path: the first echo arrives after the shortest line at the fixed size, at any "
          "Space",
          "[plugin]")
{
    const auto rate = GENERATE(44100.0, 48000.0, 96000.0);
    const auto spaceValue = GENERATE(0.0f, 1.0f);
    INFO("sample rate " << rate << ", space " << spaceValue);

    const auto output = wetImpulseResponse(rate, impulse, impulse, spaceValue, 0.5);
    // The size is fixed (D8): Space must not move the arrival. The line is
    // read with interpolation, so the first sample it can give is at the
    // whole part of its length.
    const auto firstArrival = static_cast<int>(shortestLineMs / 1000.0 * rate *
                                               static_cast<double>(costalejana::macro::tankSize));
    // The pre-diffuser passes part of the impulse at once, so the first echo
    // shows within a millisecond; a longer line would leave it silent.
    const auto echoWindowEnd = firstArrival + static_cast<int>(rate / 1000.0);

    for (int channel = 0; channel < 2; ++channel)
    {
        INFO("channel " << channel);
        for (int sample = 0; sample < firstArrival; ++sample)
        {
            REQUIRE(std::abs(output.getSample(channel, sample)) <= 0.0f);
        }
        CHECK(energyBetween(output, channel, firstArrival, echoWindowEnd) > 0.0);
    }
}

TEST_CASE("Wet path: the tail lasts longer at a larger Space", "[plugin]")
{
    // One second after the impulse, Space 0 (RT60 0.8 s) has fallen far
    // further than Space 0.5 (RT60 6 s).
    const auto small = wetImpulseResponse(sampleRate, impulse, impulse, 0.0f, 1.5);
    const auto large = wetImpulseResponse(sampleRate, impulse, impulse, 0.5f, 1.5);
    const auto from = static_cast<int>(sampleRate);
    const auto to = small.getNumSamples();

    for (int channel = 0; channel < 2; ++channel)
    {
        INFO("channel " << channel);
        CHECK(energyBetween(large, channel, from, to) > energyBetween(small, channel, from, to));
    }
}

TEST_CASE("Wet path: stereo input is summed to mono and the two outputs differ", "[plugin]")
{
    // (L + R) * 0.5: an impulse on the left only gives the same mono input
    // as half of it on both channels.
    const auto leftOnly = wetImpulseResponse(sampleRate, impulse, 0.0f, 0.5f, 0.5);
    const auto both = wetImpulseResponse(sampleRate, impulse * 0.5f, impulse * 0.5f, 0.5f, 0.5);

    CHECK(maxDifference(leftOnly, 0, both, 0) <= dryTolerance);
    CHECK(maxDifference(leftOnly, 1, both, 1) <= dryTolerance);
    // Decorrelated taps (SPEC 1.3): left and right are different signals.
    CHECK(maxDifference(leftOnly, 0, leftOnly, 1) > 0.0f);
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

namespace
{

// 2 s of a 220 Hz sine at -20 dBFS, wet only.
[[nodiscard]] juce::AudioBuffer<float>
wetSine(std::vector<costalejana::render::ParameterValue> parameters)
{
    auto input = costalejana::render::sine(sampleRate, 2.0, 220.0);
    input.applyGain(0.1f);
    parameters.push_back({.id = "mix", .value = 1.0f});
    return costalejana::render::renderThroughProcessor(
        input, {
                   .sampleRate = sampleRate,
                   .blockSizes = costalejana::render::BlockSizes::fixed(blockSize),
                   .parameters = std::move(parameters),
                   .changes = {},
               });
}

// Energy of the change from each sample to the next: grows with the highs.
[[nodiscard]] double highFrequencyEnergy(const juce::AudioBuffer<float>& buffer, int channel,
                                         int end)
{
    double energy = 0.0;
    for (int sample = 1; sample < end; ++sample)
    {
        const auto step = static_cast<double>(buffer.getSample(channel, sample) -
                                              buffer.getSample(channel, sample - 1));
        energy += step * step;
    }
    return energy;
}

} // namespace

TEST_CASE("Wet path: Shimmer and Interval change the wet signal, and Interval needs Shimmer",
          "[plugin]")
{
    const auto plain = wetSine({{.id = "shimmer", .value = 0.0f}});
    const auto plainFifth =
        wetSine({{.id = "shimmer", .value = 0.0f}, {.id = "interval", .value = 1.0f}});
    const auto octave = wetSine({{.id = "shimmer", .value = 1.0f}});
    const auto fifth =
        wetSine({{.id = "shimmer", .value = 1.0f}, {.id = "interval", .value = 1.0f}});
    const auto both =
        wetSine({{.id = "shimmer", .value = 1.0f}, {.id = "interval", .value = 2.0f}});

    // About a tenth of the input's peak: far above rounding.
    constexpr float clearlyDifferent = 0.01f;
    CHECK(maxDifference(plain, 0, octave, 0) > clearlyDifferent);
    CHECK(maxDifference(octave, 0, fifth, 0) > clearlyDifferent);
    CHECK(maxDifference(octave, 0, both, 0) > clearlyDifferent);
    CHECK(maxDifference(fifth, 0, both, 0) > clearlyDifferent);
    CHECK(maxDifference(plain, 0, plainFifth, 0) <= 0.0f);
}

TEST_CASE("Wet path: Tone colours both wet outputs before any trip around the loop", "[plugin]")
{
    // Nothing that has gone around the loop comes out before twice the
    // shortest line at the tank's real size: until then only the wet output
    // chain has acted.
    const auto render = [](float toneValue)
    {
        auto input = costalejana::render::impulse(sampleRate, 0.2);
        input.applyGain(impulse);
        return costalejana::render::renderThroughProcessor(
            input, {
                       .sampleRate = sampleRate,
                       .blockSizes = costalejana::render::BlockSizes::fixed(blockSize),
                       .parameters =
                           {
                               {.id = "mix", .value = 1.0f},
                               {.id = "space", .value = 1.0f},
                               {.id = "tone", .value = toneValue},
                           },
                       .changes = {},
                   });
    };
    const auto dark = render(0.0f);
    const auto bright = render(1.0f);
    const auto beforeFirstReturn =
        static_cast<int>(1.9 * shortestLineMs / 1000.0 * sampleRate *
                         static_cast<double>(costalejana::macro::tankSize));

    for (int channel = 0; channel < 2; ++channel)
    {
        INFO("channel " << channel);
        CHECK(highFrequencyEnergy(bright, channel, beforeFirstReturn) >
              10.0 * highFrequencyEnergy(dark, channel, beforeFirstReturn));
    }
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

namespace
{

// Sample rates the processor refuses: no buffer size can come from the first
// five, and the last three lie outside the 8 to 384 kHz the processor accepts,
// just past each end and absurdly far.
[[nodiscard]] double unusableSampleRate()
{
    return GENERATE(0.0, -48000.0, std::numeric_limits<double>::quiet_NaN(),
                    std::numeric_limits<double>::infinity(),
                    -std::numeric_limits<double>::infinity(), 7999.0, 384001.0, 1e300);
}

} // namespace

TEST_CASE("An unusable sample rate leaves the processor unprepared: audio passes untouched",
          "[plugin]")
{
    const auto rate = unusableSampleRate();
    INFO("sample rate " << rate);
    costalejana::PluginProcessor processor;
    processor.prepareToPlay(rate, blockSize);
    juce::AudioBuffer<float> buffer(2, blockSize);
    fillWithNoise(buffer);
    const juce::AudioBuffer<float> input(buffer);
    juce::MidiBuffer midi;

    processor.processBlock(buffer, midi);

    CHECK(maxDifference(buffer, 0, input, 0) <= 0.0f);
    CHECK(maxDifference(buffer, 1, input, 1) <= 0.0f);
}

TEST_CASE("An unusable sample rate after a valid one changes nothing", "[plugin]")
{
    const auto rate = unusableSampleRate();
    INFO("sample rate " << rate);
    costalejana::PluginProcessor processor;
    costalejana::PluginProcessor undisturbed;
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::AudioBuffer<float> expected(2, blockSize);
    juce::MidiBuffer midi;
    prepare(processor, juce::AudioChannelSet::stereo());
    prepare(undisturbed, juce::AudioChannelSet::stereo());

    // Long enough (0.5 s) for the tank to be sounding when the bad rate comes:
    // a processor that had cleared it would differ.
    constexpr int blocksBefore = 47;
    for (int block = 0; block < blocksBefore; ++block)
    {
        fillWithNoise(buffer);
        fillWithNoise(expected);
        processor.processBlock(buffer, midi);
        undisturbed.processBlock(expected, midi);
    }
    processor.prepareToPlay(rate, blockSize);
    fillWithNoise(buffer);
    fillWithNoise(expected);
    processor.processBlock(buffer, midi);
    undisturbed.processBlock(expected, midi);

    CHECK(maxDifference(buffer, 0, expected, 0) <= 0.0f);
    CHECK(maxDifference(buffer, 1, expected, 1) <= 0.0f);
}

TEST_CASE("The ends of the accepted sample rate range prepare the processor", "[plugin]")
{
    const auto rate = GENERATE(8000.0, 384000.0);
    INFO("sample rate " << rate);
    costalejana::PluginProcessor processor;
    processor.prepareToPlay(rate, blockSize);
    juce::AudioBuffer<float> buffer(2, blockSize);
    fillWithNoise(buffer);
    const juce::AudioBuffer<float> input(buffer);
    juce::MidiBuffer midi;

    processor.processBlock(buffer, midi);

    // Mix is at its default (0.35): a prepared processor turns the dry signal
    // down, an unprepared one returns it untouched.
    CHECK(maxDifference(buffer, 0, input, 0) > 0.0f);
    CHECK(maxDifference(buffer, 1, input, 1) > 0.0f);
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
