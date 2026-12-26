#include "plugin/PluginProcessor.h"
#include "render/Renderer.h"
#include "render/Signals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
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

namespace
{

// The RMS level in dB of one channel over `count` samples from `start`.
[[nodiscard]] double rmsDb(const juce::AudioBuffer<float>& buffer, int channel, int start,
                           int count)
{
    return 20.0 * std::log10(static_cast<double>(buffer.getRMSLevel(channel, start, count)));
}

} // namespace

TEST_CASE("Freeze: engaging again during a release keeps the gain in effect", "[plugin][freeze]")
{
    // While frozen the pad keeps the auto gain it had when Freeze engaged;
    // released, the gain glides back to the table. Engaging again halfway
    // must start from the gain in effect, not jump to a new one (slice 5
    // review). Frozen at Space 1 (-4.0 dB at Shimmer 0.5) with Space moved
    // to 0 (+5.6 dB), the two gains are far apart, so a jump shows.
    //
    // Two renders, identical until Freeze engages again in one of them: over
    // the first millisecond after that the tank content is still the same, so
    // the level difference is the gain step.
    constexpr int block = 512;
    constexpr int releaseBlock = 330; // 3.52 s
    constexpr int reengageSample = (releaseBlock + 1) * block;
    constexpr int windowSamples = 48; // 1 ms
    const auto at = [](int sample) { return static_cast<double>(sample) / sampleRate; };

    // Freeze at 1 s takes 2 s at Space 1, so the pad is frozen from 3 s.
    std::vector<ParameterChange> changes{
        {.atSeconds = 1.0, .id = "freeze", .value = 1.0f},
        {.atSeconds = 3.2, .id = "space", .value = 0.0f},
        // Space has settled at 0, so the release takes 20 ms: engaging again
        // one block later lands about halfway.
        {.atSeconds = at(releaseBlock * block), .id = "freeze", .value = 0.0f},
    };
    const auto renderWith = [&](std::vector<ParameterChange> renderChanges)
    {
        return costalejana::render::renderThroughProcessor(
            noise(), {
                         .sampleRate = sampleRate,
                         .blockSizes = costalejana::render::BlockSizes::fixed(block),
                         .parameters =
                             {
                                 {.id = "space", .value = 1.0f},
                                 {.id = "shimmer", .value = 0.5f},
                                 {.id = "tone", .value = 0.5f},
                                 {.id = "mix", .value = 1.0f},
                                 {.id = "interval", .value = 2.0f},
                             },
                         .changes = std::move(renderChanges),
                     });
    };
    const auto released = renderWith(changes);
    changes.push_back({.atSeconds = at(reengageSample), .id = "freeze", .value = 1.0f});
    const auto reengaged = renderWith(changes);

    INFO("Space 1, Shimmer 0.5, Tone 0.5, Mix 1, Octave + Fifth; Freeze on at 1 s, Space to 0 "
         "at 3.2 s, Freeze off at "
         << at(releaseBlock * block) << " s and on again at " << at(reengageSample) << " s");
    REQUIRE(peakFrom(released, at(reengageSample)) > 1e-3f);
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto stepDb = rmsDb(reengaged, channel, reengageSample, windowSamples) -
                            rmsDb(released, channel, reengageSample, windowSamples);
        INFO("channel " << channel << ": level step " << stepDb << " dB over the first 1 ms");
        CHECK(std::abs(stepDb) < 0.5);
    }
}

TEST_CASE("Freeze: at extreme settings a frozen pad stays finite for 30 s",
          "[plugin][freeze][slow]")
{
    // A frozen tank does not decay, so a NaN or Inf that got in would stay
    // for ever. None can come from the input today (both entry points drop
    // non-finite samples); this checks that none is made inside, at the
    // settings that push the loop hardest (slice 5 review, Security L1).
    constexpr double freezeAt = 1.0;
    // At Space 1 the transition takes 2 s.
    constexpr double frozenFrom = 3.0;
    constexpr double frozenSeconds = 30.0;
    const auto tone = GENERATE(0.0f, 1.0f);

    // White noise at +12 dB over full scale until the pad is frozen, then
    // silence: possible on a float bus, and loud enough to drive the loop
    // saturation and the wet limiter.
    auto input = costalejana::render::whiteNoise(sampleRate, frozenFrom + frozenSeconds, 20261226);
    input.applyGain(std::pow(10.0f, 12.0f / 20.0f));
    const auto silentFrom = static_cast<int>(frozenFrom * sampleRate);
    for (int channel = 0; channel < input.getNumChannels(); ++channel)
    {
        input.clear(channel, silentFrom, input.getNumSamples() - silentFrom);
    }

    const auto output = costalejana::render::renderThroughProcessor(
        input, {
                   .sampleRate = sampleRate,
                   .blockSizes = costalejana::render::BlockSizes::fixed(blockSize),
                   .parameters =
                       {
                           {.id = "space", .value = 1.0f},
                           {.id = "shimmer", .value = 1.0f},
                           {.id = "tone", .value = tone},
                           {.id = "mix", .value = 1.0f},
                           {.id = "interval", .value = 2.0f},
                       },
                   .changes = {{.atSeconds = freezeAt, .id = "freeze", .value = 1.0f}},
               });

    int nonFinite = 0;
    for (int channel = 0; channel < 2; ++channel)
    {
        for (int sample = 0; sample < output.getNumSamples(); ++sample)
        {
            if (!std::isfinite(output.getSample(channel, sample)))
            {
                ++nonFinite;
            }
        }
    }
    INFO("Space 1, Shimmer 1, Tone "
         << tone << ", Mix 1, Octave + Fifth; noise at +12 dBFS, Freeze "
         << "on at " << freezeAt << " s, then " << frozenSeconds << " s frozen in silence");
    CHECK(nonFinite == 0);
    // A pad was still there at the end, so the check covered a live loop.
    CHECK(peakFrom(output, frozenFrom + frozenSeconds - 1.0) > 1e-3f);
}
