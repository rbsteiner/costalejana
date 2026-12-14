#include "render/Metrics.h"
#include "render/Signals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <limits>
#include <stdexcept>

// Render metrics (SPEC 4.3), tested on signals with known answers before the
// render tests rely on them.

namespace
{

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;
using costalejana::render::mean;
using costalejana::render::windowedRms;

constexpr double sampleRate = 48000.0;

// 220 Hz completes exactly 22 cycles in 100 ms, so a 100 ms window of the sine
// holds whole cycles.
constexpr double sineHz = 220.0;
constexpr double windowSeconds = 0.1;

// One channel holding `value` in every sample.
[[nodiscard]] juce::AudioBuffer<float> constant(double seconds, float value)
{
    juce::AudioBuffer<float> buffer(1, static_cast<int>(std::lround(seconds * sampleRate)));
    buffer.clear();
    juce::FloatVectorOperations::fill(buffer.getWritePointer(0), value, buffer.getNumSamples());
    return buffer;
}

[[nodiscard]] int samplesIn(double seconds)
{
    return static_cast<int>(std::lround(seconds * sampleRate));
}

} // namespace

TEST_CASE("Windowed RMS: a full-scale sine measures 1/sqrt(2) in every window", "[unit][render]")
{
    const auto rms = windowedRms(costalejana::render::sine(sampleRate, 1.0, sineHz), 0,
                                 windowSeconds, sampleRate);

    REQUIRE(rms.size() == 10);
    for (const auto value : rms)
    {
        CHECK_THAT(value, WithinRel(1.0f / std::sqrt(2.0f), 1e-5f));
    }
}

TEST_CASE("Windowed RMS: each window measures only its own samples", "[unit][render]")
{
    // Window k holds the value k, so a window that strays into its neighbour
    // measures something else.
    constexpr int numWindows = 4;
    const auto windowSamples = samplesIn(windowSeconds);
    juce::AudioBuffer<float> steps(1, numWindows * windowSamples);
    for (int sample = 0; sample < steps.getNumSamples(); ++sample)
    {
        const int window = sample / windowSamples;
        steps.setSample(0, sample, static_cast<float>(window));
    }

    const auto rms = windowedRms(steps, 0, windowSeconds, sampleRate);

    REQUIRE(rms.size() == numWindows);
    for (int window = 0; window < numWindows; ++window)
    {
        CHECK_THAT(rms[static_cast<std::size_t>(window)],
                   WithinAbs(static_cast<double>(window), 0.0));
    }
}

TEST_CASE("Windowed RMS: a trailing partial window is dropped", "[unit][render]")
{
    const auto rms = windowedRms(constant(1.05, 0.5f), 0, windowSeconds, sampleRate);

    CHECK(rms.size() == 10);
}

TEST_CASE("Windowed RMS: a window with NaN or Inf measures +infinity", "[unit][render]")
{
    const auto bad =
        GENERATE(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity());
    INFO("bad sample " << bad);

    auto buffer = constant(0.3, 0.5f);
    const auto badSample = samplesIn(windowSeconds) + 10; // inside window 1
    buffer.setSample(0, badSample, bad);

    const auto rms = windowedRms(buffer, 0, windowSeconds, sampleRate);

    REQUIRE(rms.size() == 3);
    CHECK_THAT(rms[0], WithinRel(0.5f, 1e-6f));
    CHECK(std::isinf(rms[1]));
    CHECK(rms[1] > 0.0f);
    CHECK_THAT(rms[2], WithinRel(0.5f, 1e-6f));
}

TEST_CASE("Windowed RMS: a window shorter than one sample is rejected", "[unit][render]")
{
    CHECK_THROWS_AS(windowedRms(constant(0.1, 0.5f), 0, 0.0, sampleRate), std::invalid_argument);
}

TEST_CASE("Mean: a constant measures its value", "[unit][render]")
{
    CHECK_THAT(mean(constant(1.0, 0.25f), 0), WithinRel(0.25f, 1e-6f));
}

TEST_CASE("Mean: a sine over whole cycles measures zero", "[unit][render]")
{
    CHECK_THAT(mean(costalejana::render::sine(sampleRate, 1.0, sineHz), 0), WithinAbs(0.0, 1e-6));
}

TEST_CASE("Mean: NaN or Inf measures +infinity", "[unit][render]")
{
    const auto bad =
        GENERATE(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity());
    INFO("bad sample " << bad);

    auto buffer = constant(0.1, 0.5f);
    buffer.setSample(0, 100, bad);

    const auto value = mean(buffer, 0);

    CHECK(std::isinf(value));
    CHECK(value > 0.0f);
}
