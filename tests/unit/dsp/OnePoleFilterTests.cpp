#include "dsp/OnePoleFilter.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

// First-order filter unit tests (SPEC 4.2: response at the cutoff within
// tolerance of -3 dB).

namespace
{

using Catch::Matchers::WithinAbs;
using costalejana::dsp::OnePoleFilter;

enum class Type : std::uint8_t
{
    lowPass,
    highPass,
};

[[nodiscard]] float processAs(Type type, OnePoleFilter& filter, float input, float coefficient)
{
    return type == Type::lowPass ? filter.lowPass(input, coefficient)
                                 : filter.highPass(input, coefficient);
}

// Level of a sine after the filter, in dB relative to the input, once the
// filter has settled.
[[nodiscard]] double gainDb(Type type, float cutoffHz, double sineHz, double sampleRate)
{
    OnePoleFilter filter;
    const auto coefficient =
        OnePoleFilter::coefficientFor(cutoffHz, static_cast<float>(sampleRate));
    const auto second = static_cast<int>(sampleRate);
    double inputEnergy = 0.0;
    double outputEnergy = 0.0;
    for (int sample = 0; sample < 2 * second; ++sample)
    {
        const auto input = std::sin(2.0 * std::numbers::pi * sineHz * sample / sampleRate);
        const auto output =
            static_cast<double>(processAs(type, filter, static_cast<float>(input), coefficient));
        // The first second is left out: the filter is still settling.
        if (sample >= second)
        {
            inputEnergy += input * input;
            outputEnergy += output * output;
        }
    }
    return 10.0 * std::log10(outputEnergy / inputEnergy);
}

} // namespace

TEST_CASE("One-pole filter: -3 dB at the cutoff, at every sample rate", "[unit][dsp]")
{
    const auto type = GENERATE(Type::lowPass, Type::highPass);
    const auto cutoffHz = GENERATE(100.0f, 1500.0f, 16000.0f);
    const auto sampleRate = GENERATE(44100.0, 48000.0, 96000.0);
    INFO((type == Type::lowPass ? "low-pass" : "high-pass")
         << " at " << cutoffHz << " Hz, sample rate " << sampleRate);

    CHECK_THAT(gainDb(type, cutoffHz, static_cast<double>(cutoffHz), sampleRate),
               WithinAbs(-3.01, 0.05));
}

TEST_CASE("One-pole filter: 6 dB per octave on one side, untouched on the other", "[unit][dsp]")
{
    // Three octaves from the cutoff: 10 log10(1 + 8^2) = 18.1 dB on the side
    // the filter cuts, 10 log10(1 + 1/8^2) = 0.07 dB on the other.
    CHECK_THAT(gainDb(Type::lowPass, 800.0f, 6400.0, 48000.0), WithinAbs(-18.1, 1.0));
    CHECK_THAT(gainDb(Type::lowPass, 800.0f, 100.0, 48000.0), WithinAbs(-0.07, 0.02));
    CHECK_THAT(gainDb(Type::highPass, 800.0f, 100.0, 48000.0), WithinAbs(-18.1, 1.0));
    CHECK_THAT(gainDb(Type::highPass, 800.0f, 6400.0, 48000.0), WithinAbs(-0.07, 0.02));
}

TEST_CASE("One-pole filter: a high-pass at 5 Hz removes a constant", "[unit][dsp]")
{
    OnePoleFilter filter;
    const auto coefficient = OnePoleFilter::coefficientFor(5.0f, 48000.0f);
    float output = 1.0f;
    for (int sample = 0; sample < 48000; ++sample)
    {
        output = filter.highPass(1.0f, coefficient);
    }
    CHECK_THAT(output, WithinAbs(0.0, 1e-5));
}

TEST_CASE("One-pole filter: the cutoff can jump at any sample without a step", "[unit][dsp]")
{
    // Once a low-pass has settled on a constant, its output is that constant
    // whatever the cutoff: a jump must not show. It would if the memory
    // depended on the cutoff it was stored with.
    OnePoleFilter filter;
    const auto low = OnePoleFilter::coefficientFor(1500.0f, 48000.0f);
    const auto high = OnePoleFilter::coefficientFor(16000.0f, 48000.0f);
    float largestError = 0.0f;
    for (int sample = 0; sample < 4800; ++sample)
    {
        const auto output = filter.lowPass(0.5f, sample % 2 == 0 ? low : high);
        if (sample >= 2400)
        {
            largestError = std::max(largestError, std::abs(output - 0.5f));
        }
    }
    CHECK_THAT(largestError, WithinAbs(0.0, 1e-6));
}

TEST_CASE("One-pole filter: a cutoff above half the sample rate stays stable", "[unit][dsp]")
{
    OnePoleFilter filter;
    const auto coefficient = OnePoleFilter::coefficientFor(16000.0f, 22050.0f);
    CHECK(coefficient > 0.0f);
    CHECK(coefficient < 1.0f);

    float output = filter.lowPass(1.0f, coefficient);
    for (int sample = 0; sample < 22050; ++sample)
    {
        output = filter.lowPass(0.0f, coefficient);
    }
    CHECK_THAT(output, WithinAbs(0.0, 1e-6));
}

TEST_CASE("One-pole filter: reset clears the memory", "[unit][dsp]")
{
    OnePoleFilter filter;
    const auto coefficient = OnePoleFilter::coefficientFor(100.0f, 48000.0f);
    for (int sample = 0; sample < 1000; ++sample)
    {
        static_cast<void>(filter.lowPass(1.0f, coefficient));
    }
    filter.reset();
    CHECK_THAT(filter.lowPass(0.0f, coefficient), WithinAbs(0.0, 0.0));
}
