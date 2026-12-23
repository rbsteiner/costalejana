#include "plugin/PluginProcessor.h"
#include "render/Renderer.h"
#include "render/Signals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

// Freeze (SPEC 1.4): once the transition is over, the tank takes no input and
// the pad no longer depends on Space, Shimmer or Interval. B3 and B4 come with
// the slice 5 criteria.

namespace
{

using Catch::Matchers::WithinAbs;
using costalejana::render::ParameterChange;
using costalejana::render::ParameterValue;

constexpr double sampleRate = 48000.0;
constexpr int blockSize = 512;
constexpr double renderSeconds = 4.0;

// Freeze engages at 1 s. At Space 0.5 the transition takes 0.5 s
// (int_freeze_time), so it is over well before the comparisons start.
constexpr double freezeAtSeconds = 1.0;
constexpr double frozenFromSeconds = 1.6;

// Wet only, so the output is the pad alone.
[[nodiscard]] std::vector<ParameterValue> settings()
{
    return {
        {.id = "space", .value = 0.5f},    {.id = "shimmer", .value = 0.5f},
        {.id = "tone", .value = 0.5f},     {.id = "mix", .value = 1.0f},
        {.id = "interval", .value = 2.0f},
    };
}

// Seeded white noise at -20 dBFS: a loud, dense input that fills the tank.
[[nodiscard]] juce::AudioBuffer<float> noise()
{
    auto input = costalejana::render::whiteNoise(sampleRate, renderSeconds, 20261223);
    input.applyGain(0.1f);
    return input;
}

[[nodiscard]] juce::AudioBuffer<float> render(const juce::AudioBuffer<float>& input,
                                              std::vector<ParameterChange> changes)
{
    changes.insert(changes.begin(),
                   ParameterChange{.atSeconds = freezeAtSeconds, .id = "freeze", .value = 1.0f});
    return costalejana::render::renderThroughProcessor(
        input, {
                   .sampleRate = sampleRate,
                   .blockSizes = costalejana::render::BlockSizes::fixed(blockSize),
                   .parameters = settings(),
                   .changes = std::move(changes),
               });
}

// The largest difference between the two outputs from `fromSeconds` on.
[[nodiscard]] float maxDifferenceFrom(const juce::AudioBuffer<float>& a,
                                      const juce::AudioBuffer<float>& b, double fromSeconds)
{
    float difference = 0.0f;
    for (int channel = 0; channel < 2; ++channel)
    {
        for (auto sample = static_cast<int>(fromSeconds * sampleRate); sample < a.getNumSamples();
             ++sample)
        {
            difference = std::max(
                difference, std::abs(a.getSample(channel, sample) - b.getSample(channel, sample)));
        }
    }
    return difference;
}

// Peak of the output from `fromSeconds` on: proves there is a pad to compare.
[[nodiscard]] float peakFrom(const juce::AudioBuffer<float>& buffer, double fromSeconds)
{
    const auto start = static_cast<int>(fromSeconds * sampleRate);
    return std::max(buffer.getMagnitude(0, start, buffer.getNumSamples() - start),
                    buffer.getMagnitude(1, start, buffer.getNumSamples() - start));
}

} // namespace

TEST_CASE("Freeze: once frozen, the input no longer reaches the pad", "[plugin][freeze]")
{
    const auto withNoise = noise();
    // The same noise, silent from the moment the comparison starts.
    auto silentLater = noise();
    const auto silentFrom = static_cast<int>(frozenFromSeconds * sampleRate);
    for (int channel = 0; channel < silentLater.getNumChannels(); ++channel)
    {
        silentLater.clear(channel, silentFrom, silentLater.getNumSamples() - silentFrom);
    }

    const auto fed = render(withNoise, {});
    const auto starved = render(silentLater, {});

    INFO("Space 0.5, Shimmer 0.5, Tone 0.5, Mix 1, Octave + Fifth; Freeze on at "
         << freezeAtSeconds << " s; compared from " << frozenFromSeconds << " s");
    REQUIRE(peakFrom(fed, frozenFromSeconds) > 1e-3f);
    // Bit-identical: frozen, the weights are exactly 0 and 1.
    CHECK_THAT(maxDifferenceFrom(fed, starved, frozenFromSeconds), WithinAbs(0.0, 0.0));
}

TEST_CASE("Freeze: once frozen, Space, Shimmer and Interval leave the pad alone",
          "[plugin][freeze]")
{
    const auto input = noise();
    const auto still = render(input, {});
    // Space moves the decay, the diffusion, the modulation and the auto gain;
    // Shimmer the shifted share and the auto gain; Interval the voices.
    const auto moved =
        render(input, {
                          {.atSeconds = frozenFromSeconds, .id = "space", .value = 1.0f},
                          {.atSeconds = frozenFromSeconds, .id = "shimmer", .value = 0.0f},
                          {.atSeconds = frozenFromSeconds, .id = "interval", .value = 0.0f},
                      });

    INFO("Space 0.5, Shimmer 0.5, Tone 0.5, Mix 1, Octave + Fifth; Freeze on at "
         << freezeAtSeconds << " s; at " << frozenFromSeconds
         << " s Space to 1, Shimmer to 0, Interval to Octave");
    REQUIRE(peakFrom(still, frozenFromSeconds) > 1e-3f);
    // Bit-identical: frozen, the weights are exactly 0 and 1.
    CHECK_THAT(maxDifferenceFrom(still, moved, frozenFromSeconds), WithinAbs(0.0, 0.0));
}

TEST_CASE("Freeze: the reported tail is infinite while Freeze is on", "[plugin][freeze]")
{
    costalejana::PluginProcessor processor;
    auto* freeze = costalejana::render::findParameter(processor, "freeze");
    REQUIRE(freeze != nullptr);
    REQUIRE(std::isfinite(processor.getTailLengthSeconds()));

    freeze->setValueNotifyingHost(1.0f);
    CHECK(std::isinf(processor.getTailLengthSeconds()));
    CHECK(processor.getTailLengthSeconds() > 0.0);
}
