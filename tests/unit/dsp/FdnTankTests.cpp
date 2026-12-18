#include "dsp/FdnTank.h"
#include "render/Signals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

// FDN tank (SPEC 1.3): echoes arrive after the line lengths scaled by size,
// the tail falls at the rate the RT60 asks for, and the two outputs differ.

namespace
{

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinULP;
using costalejana::dsp::FdnTank;

constexpr double sampleRate = 48000.0;

// The SPEC 1.3 lengths at size 1, in samples at 48 kHz.
constexpr std::array<float, FdnTank::lineCount> specLengths{
    4799, 5623, 6569, 7687, 8999, 10513, 12301, 14401,
};

// Short even lengths for the arrival tests: at size 0.5 they stay whole, so
// every echo lands exactly on one sample.
constexpr std::array<float, FdnTank::lineCount> shortLengths{
    200, 234, 274, 320, 374, 438, 512, 600,
};

struct StereoSignal
{
    std::vector<float> left;
    std::vector<float> right;
};

// Feeds a single 1 followed by silence for `length` samples.
[[nodiscard]] StereoSignal impulseResponse(FdnTank& tank, std::size_t length, float size,
                                           float rt60)
{
    StereoSignal response;
    response.left.reserve(length);
    response.right.reserve(length);
    for (std::size_t sample = 0; sample < length; ++sample)
    {
        const auto output = tank.process(sample == 0 ? 1.0f : 0.0f, size, rt60);
        response.left.push_back(output.left);
        response.right.push_back(output.right);
    }
    return response;
}

[[nodiscard]] double energyBetween(const std::vector<float>& signal, double startSeconds,
                                   double endSeconds)
{
    const auto start = static_cast<std::size_t>(startSeconds * sampleRate);
    const auto end = static_cast<std::size_t>(endSeconds * sampleRate);
    double energy = 0.0;
    for (std::size_t sample = start; sample < end; ++sample)
    {
        energy += static_cast<double>(signal[sample]) * static_cast<double>(signal[sample]);
    }
    return energy;
}

[[nodiscard]] double decibels(double energyRatio)
{
    return 10.0 * std::log10(energyRatio);
}

} // namespace

TEST_CASE("FDN tank: nothing comes out before the shortest line, scaled by size", "[unit][dsp]")
{
    const auto size = GENERATE(1.0f, 0.5f);
    FdnTank tank;
    tank.prepare(shortLengths, sampleRate);

    const auto firstArrival = static_cast<std::size_t>(shortLengths[0] * size);
    const auto response = impulseResponse(tank, firstArrival + 1, size, 1.0f);

    for (std::size_t sample = 0; sample < firstArrival; ++sample)
    {
        REQUIRE_THAT(response.left[sample], WithinULP(0.0f, 0));
        REQUIRE_THAT(response.right[sample], WithinULP(0.0f, 0));
    }
    // Line 0 carries the impulse at 1/sqrt(8) and both taps read it with
    // a + sign and 1/sqrt(8): 1/8.
    REQUIRE_THAT(response.left[firstArrival], WithinULP(0.125f, 4));
    REQUIRE_THAT(response.right[firstArrival], WithinULP(0.125f, 4));
}

TEST_CASE("FDN tank: each line reaches the two outputs with its own signs", "[unit][dsp]")
{
    FdnTank tank;
    tank.prepare(shortLengths, sampleRate);

    const auto response =
        impulseResponse(tank, static_cast<std::size_t>(shortLengths[3]) + 1, 1.0f, 1.0f);

    // Line 1: left -, right +. Line 2: left +, right -. Line 3: both -.
    const auto line1 = static_cast<std::size_t>(shortLengths[1]);
    const auto line2 = static_cast<std::size_t>(shortLengths[2]);
    const auto line3 = static_cast<std::size_t>(shortLengths[3]);
    REQUIRE_THAT(response.left[line1], WithinULP(-0.125f, 4));
    REQUIRE_THAT(response.right[line1], WithinULP(0.125f, 4));
    REQUIRE_THAT(response.left[line2], WithinULP(0.125f, 4));
    REQUIRE_THAT(response.right[line2], WithinULP(-0.125f, 4));
    REQUIRE_THAT(response.left[line3], WithinULP(-0.125f, 4));
    REQUIRE_THAT(response.right[line3], WithinULP(-0.125f, 4));
}

TEST_CASE("FDN tank: the tail falls at the rate the RT60 asks for, at any size", "[unit][dsp]")
{
    const auto size = GENERATE(1.0f, 0.4f);
    const auto rt60 = GENERATE(1.0f, 2.0f);
    FdnTank tank;
    tank.prepare(specLengths, sampleRate);

    const auto response =
        impulseResponse(tank, static_cast<std::size_t>(2.0 * sampleRate), size, rt60);

    // Every path through the tank takes some time t and is scaled by
    // 10^(-3 t / rt60): over half an RT60 the tail falls by 30 dB. The
    // windows are long enough to hold many echoes, so that the measure
    // reflects the decay and not where single echoes happen to land.
    constexpr double windowSeconds = 0.2;
    constexpr double earlyStart = 0.4;
    const auto lateStart = earlyStart + (static_cast<double>(rt60) / 2.0);
    const auto early = energyBetween(response.left, earlyStart, earlyStart + windowSeconds);
    const auto late = energyBetween(response.left, lateStart, lateStart + windowSeconds);

    REQUIRE_THAT(decibels(late / early), WithinAbs(-30.0, 3.0));
}

TEST_CASE("FDN tank: the two outputs are different signals", "[unit][dsp]")
{
    FdnTank tank;
    tank.prepare(specLengths, sampleRate);

    const auto response = impulseResponse(tank, static_cast<std::size_t>(sampleRate), 1.0f, 2.0f);

    REQUIRE(energyBetween(response.left, 0.0, 1.0) > 0.0);
    REQUIRE(energyBetween(response.right, 0.0, 1.0) > 0.0);
    REQUIRE(response.left != response.right);
}

TEST_CASE("FDN tank: a NaN or infinite input enters as silence", "[unit][dsp]")
{
    const auto badInput =
        GENERATE(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                 -std::numeric_limits<float>::infinity());
    FdnTank poisoned;
    FdnTank clean;
    poisoned.prepare(shortLengths, sampleRate);
    clean.prepare(shortLengths, sampleRate);

    (void)poisoned.process(badInput, 1.0f, 1.0f);
    (void)clean.process(0.0f, 1.0f, 1.0f);
    // The same impulse afterwards must come out the same from both.
    const auto poisonedResponse = impulseResponse(poisoned, 2000, 1.0f, 1.0f);
    const auto cleanResponse = impulseResponse(clean, 2000, 1.0f, 1.0f);

    REQUIRE(poisonedResponse.left == cleanResponse.left);
    REQUIRE(poisonedResponse.right == cleanResponse.right);
}

TEST_CASE("FDN tank: sweeping the size keeps the tail finite and decaying", "[unit][dsp]")
{
    FdnTank tank;
    tank.prepare(specLengths, sampleRate);
    constexpr float rt60 = 0.5f;

    // One second of noise while the size sweeps down to the minimum and back
    // up, faster than the 1 s int_size smoother allows (SPEC 1.3).
    const auto noise = costalejana::render::whiteNoise(sampleRate, 1.0, 20261218);
    const auto sweepLength = static_cast<std::size_t>(noise.getNumSamples());
    for (std::size_t sample = 0; sample < sweepLength; ++sample)
    {
        const auto phase = static_cast<float>(sample) / static_cast<float>(sweepLength);
        // Written from the minimum up, so that rounding cannot dip below it.
        const auto size = FdnTank::minimumSize +
                          ((1.0f - FdnTank::minimumSize) * std::abs((2.0f * phase) - 1.0f));
        const auto output = tank.process(noise.getSample(0, static_cast<int>(sample)), size, rt60);
        REQUIRE(std::isfinite(output.left));
        REQUIRE(std::isfinite(output.right));
    }

    // Then two RT60s of silence: the tail must fall at least one RT60's
    // worth (60 dB), so nothing gained energy around the loop while the
    // lengths moved.
    std::vector<float> tail;
    const auto tailLength = static_cast<std::size_t>(2.0 * rt60 * sampleRate);
    tail.reserve(tailLength);
    for (std::size_t sample = 0; sample < tailLength; ++sample)
    {
        const auto output = tank.process(0.0f, 1.0f, rt60);
        REQUIRE(std::isfinite(output.left));
        tail.push_back(output.left);
    }
    const auto early = energyBetween(tail, 0.0, 0.1);
    const auto late = energyBetween(tail, 0.9, 1.0);
    REQUIRE(decibels(late / early) < -60.0);
}

TEST_CASE("FDN tank: prepared only after prepare", "[unit][dsp]")
{
    FdnTank tank;
    REQUIRE_FALSE(tank.isPrepared());
    tank.prepare(shortLengths, sampleRate);
    REQUIRE(tank.isPrepared());
}
