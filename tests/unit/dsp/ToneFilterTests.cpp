#include "dsp/ToneFilter.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>

// Tone filter unit tests (SPEC 1.3). The response of each filter on its own is
// tested in OnePoleFilterTests.cpp.

namespace
{

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinULP;
using costalejana::dsp::OnePoleFilter;
using costalejana::dsp::ToneFilter;

constexpr int sampleRate = 48000;

[[nodiscard]] ToneFilter::Coefficients coefficientsFor(float fixedHighPassHz, float lowCutHz,
                                                       float highCutHz)
{
    const auto rate = static_cast<float>(sampleRate);
    return {
        .fixedHighPass = OnePoleFilter::coefficientFor(fixedHighPassHz, rate),
        .lowCut = OnePoleFilter::coefficientFor(lowCutHz, rate),
        .highCut = OnePoleFilter::coefficientFor(highCutHz, rate),
    };
}

// Level of a sine after the filter, in dB relative to the input, once the
// filter has settled.
[[nodiscard]] double gainDb(const ToneFilter::Coefficients& coefficients, double sineHz)
{
    ToneFilter filter;
    double inputEnergy = 0.0;
    double outputEnergy = 0.0;
    for (int sample = 0; sample < 2 * sampleRate; ++sample)
    {
        const auto input = std::sin(2.0 * std::numbers::pi * sineHz * sample / sampleRate);
        const auto output =
            static_cast<double>(filter.process(static_cast<float>(input), coefficients));
        if (sample >= sampleRate)
        {
            inputEnergy += input * input;
            outputEnergy += output * output;
        }
    }
    return 10.0 * std::log10(outputEnergy / inputEnergy);
}

} // namespace

TEST_CASE("Tone filter: each of the three filters cuts at its own cutoff", "[unit][dsp]")
{
    // One filter at a time at -3 dB, with the other two several octaves away,
    // where they take at most a few tenths of a dB.
    CHECK_THAT(gainDb(coefficientsFor(400.0f, 20.0f, 16000.0f), 400.0), WithinAbs(-3.01, 0.1));
    CHECK_THAT(gainDb(coefficientsFor(20.0f, 400.0f, 16000.0f), 400.0), WithinAbs(-3.01, 0.1));
    CHECK_THAT(gainDb(coefficientsFor(20.0f, 20.0f, 1500.0f), 1500.0), WithinAbs(-3.01, 0.1));
}

TEST_CASE("Tone filter: reset clears the memory", "[unit][dsp]")
{
    const auto coefficients = coefficientsFor(100.0f, 80.0f, 8000.0f);
    ToneFilter filter;
    for (int sample = 0; sample < 1000; ++sample)
    {
        static_cast<void>(filter.process(1.0f, coefficients));
    }
    filter.reset();
    CHECK_THAT(filter.process(0.0f, coefficients), WithinULP(0.0f, 0));
}
