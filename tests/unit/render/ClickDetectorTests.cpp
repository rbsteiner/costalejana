#include "render/Metrics.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <vector>

// Click detector (SPEC 4.3), tested on signals whose answer is known before
// B6 relies on it.

namespace
{

using costalejana::render::findClicks;

constexpr double sampleRate = 48000.0;
constexpr double toneHz = 220.0;

[[nodiscard]] int samplesIn(double seconds)
{
    return static_cast<int>(std::lround(seconds * sampleRate));
}

// A mono sine whose amplitude at each sample comes from `envelope(seconds)`.
template <typename Envelope>
[[nodiscard]] juce::AudioBuffer<float> shapedSine(double seconds, double frequencyHz,
                                                  Envelope envelope)
{
    juce::AudioBuffer<float> buffer(1, samplesIn(seconds));
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const auto time = sample / sampleRate;
        const auto value = envelope(time) * std::sin(2.0 * std::numbers::pi * frequencyHz * time);
        buffer.setSample(0, sample, static_cast<float>(value));
    }
    return buffer;
}

// Adds `offset` to every sample from `start` on: a step, the textbook click.
void addStep(juce::AudioBuffer<float>& buffer, int start, float offset)
{
    for (int sample = start; sample < buffer.getNumSamples(); ++sample)
    {
        buffer.setSample(0, sample, buffer.getSample(0, sample) + offset);
    }
}

// True when there is at least one click and every click window starts within
// 1 ms of `sample`.
[[nodiscard]] bool clicksOnlyAt(const std::vector<int>& clicks, int sample)
{
    const auto tolerance = samplesIn(0.001);
    if (clicks.empty())
    {
        return false;
    }
    return std::ranges::all_of(clicks,
                               [&](int click) { return std::abs(click - sample) <= tolerance; });
}

} // namespace

TEST_CASE("Click detector: a sine faded in from silence has no click", "[unit][render]")
{
    // 100 ms of silence, a 50 ms linear fade-in, then a steady full-scale sine.
    const auto sine = shapedSine(1.0, toneHz, [](double time)
                                 { return std::clamp((time - 0.1) / 0.05, 0.0, 1.0); });

    CHECK(findClicks(sine, 0, sampleRate).empty());
}

TEST_CASE("Click detector: a slow amplitude ramp has no click", "[unit][render]")
{
    // From 0.1 to 1 over 2 s.
    const auto sine = shapedSine(2.0, toneHz, [](double time) { return 0.1 + (0.9 * time / 2.0); });

    CHECK(findClicks(sine, 0, sampleRate).empty());
}

TEST_CASE("Click detector: a step is a click, found where it happens", "[unit][render]")
{
    auto sine = shapedSine(1.0, toneHz, [](double) { return 0.5; });
    const auto stepAt = samplesIn(0.5) + 17; // inside a window, not on its edge
    addStep(sine, stepAt, 0.25f);

    const auto clicks = findClicks(sine, 0, sampleRate);

    INFO("clicks found: " << clicks.size());
    CHECK(clicksOnlyAt(clicks, stepAt));
}

TEST_CASE("Click detector: a small step on a loud low tone is a click", "[unit][render]")
{
    // The case the third difference exists for: a 50 Hz full-scale tone hides
    // a -40 dB step from a plain level or slope measurement, not from the
    // third difference.
    auto tone = shapedSine(1.0, 50.0, [](double) { return 1.0; });
    const auto stepAt = samplesIn(0.5) + 17;
    addStep(tone, stepAt, 0.01f);

    const auto clicks = findClicks(tone, 0, sampleRate);

    INFO("clicks found: " << clicks.size());
    CHECK(clicksOnlyAt(clicks, stepAt));
}

TEST_CASE("Click detector: a step below the floor in silence is not a click", "[unit][render]")
{
    // Over silence the median of the context is zero, so without the floor
    // any residue, however far below hearing, would stand out. A 1e-7 step
    // has a third difference around -149 dB, below the -120 dB floor.
    juce::AudioBuffer<float> quiet(1, samplesIn(1.0));
    quiet.clear();
    addStep(quiet, samplesIn(0.5) + 17, 1e-7f);

    CHECK(findClicks(quiet, 0, sampleRate).empty());
}
