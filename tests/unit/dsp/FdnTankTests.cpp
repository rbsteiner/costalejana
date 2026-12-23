#include "dsp/FdnTank.h"
#include "render/Signals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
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

// The fixed modulation rate of the plugin (SPEC 2.4) and the deepest
// modulation, the top of the int_mod_depth range: 2 ms at 48 kHz.
constexpr float modulationRate = 0.3f;
constexpr float deepestModulation = 96.0f;

struct StereoSignal
{
    std::vector<float> left;
    std::vector<float> right;
};

// One sample through the tank with no line processed in between.
FdnTank::StereoSample processSample(FdnTank& tank, float input, float size, float rt60,
                                    float modulationDepth)
{
    const auto reading = tank.read(size, rt60, modulationDepth, 0.0f);
    tank.write(input, reading.feedback);
    return reading.output;
}

// Feeds a single 1 followed by silence for `length` samples.
[[nodiscard]] StereoSignal impulseResponse(FdnTank& tank, std::size_t length, float size,
                                           float rt60, float modulationDepth = 0.0f)
{
    StereoSignal response;
    response.left.reserve(length);
    response.right.reserve(length);
    for (std::size_t sample = 0; sample < length; ++sample)
    {
        const auto output =
            processSample(tank, sample == 0 ? 1.0f : 0.0f, size, rt60, modulationDepth);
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

// The signal below about 500 Hz: two one-pole lowpass filters in series.
// Linear interpolation dulls the highs a little on every trip when a line
// length is fractional (PROCESS.md, slice 2 decisions), which makes the full
// band fall faster than the loop gain alone; the lows are not affected, so
// they show the loop gain.
[[nodiscard]] std::vector<float> lowBandOf(const std::vector<float>& signal)
{
    constexpr double cutoffHz = 500.0;
    const auto feedback =
        static_cast<float>(std::exp(-2.0 * std::numbers::pi * cutoffHz / sampleRate));
    std::vector<float> low;
    low.reserve(signal.size());
    float first = 0.0f;
    float second = 0.0f;
    for (const auto value : signal)
    {
        first = ((1.0f - feedback) * value) + (feedback * first);
        second = ((1.0f - feedback) * first) + (feedback * second);
        low.push_back(second);
    }
    return low;
}

} // namespace

TEST_CASE("FDN tank: nothing comes out before the shortest line, scaled by size", "[unit][dsp]")
{
    const auto size = GENERATE(1.0f, 0.5f);
    FdnTank tank;
    tank.prepare(shortLengths, sampleRate, 0.0f, modulationRate);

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
    tank.prepare(shortLengths, sampleRate, 0.0f, modulationRate);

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

TEST_CASE("FDN tank: the tail falls at the rate the RT60 asks for, at any size and modulation",
          "[unit][dsp]")
{
    const auto size = GENERATE(1.0f, 0.4f);
    const auto rt60 = GENERATE(1.0f, 2.0f);
    const auto modulationDepth = GENERATE(0.0f, deepestModulation);
    FdnTank tank;
    tank.prepare(specLengths, sampleRate, deepestModulation, modulationRate);

    const auto response = impulseResponse(tank, static_cast<std::size_t>(2.0 * sampleRate), size,
                                          rt60, modulationDepth);

    // Every path through the tank takes some time t and is scaled by
    // 10^(-3 t / rt60): over half an RT60 the tail falls by 30 dB. Measured
    // below 500 Hz, where interpolation takes nothing away (lowBandOf). The
    // windows are long enough to hold many echoes, so that the measure
    // reflects the decay and not where single echoes happen to land.
    const auto low = lowBandOf(response.left);
    constexpr double windowSeconds = 0.2;
    constexpr double earlyStart = 0.4;
    const auto lateStart = earlyStart + (static_cast<double>(rt60) / 2.0);
    const auto early = energyBetween(low, earlyStart, earlyStart + windowSeconds);
    const auto late = energyBetween(low, lateStart, lateStart + windowSeconds);

    REQUIRE_THAT(decibels(late / early), WithinAbs(-30.0, 3.0));
}

TEST_CASE("FDN tank: modulation leaves the even lines where they are", "[unit][dsp]")
{
    FdnTank tank;
    tank.prepare(specLengths, sampleRate, deepestModulation, modulationRate);

    // Lines 0 and 2 arrive before anything has come back around the loop
    // (the earliest return is at twice the shortest line), and the
    // modulated line 1 stays at least the deepest modulation away from both.
    const auto line0 = static_cast<std::size_t>(specLengths[0]);
    const auto line2 = static_cast<std::size_t>(specLengths[2]);
    const auto response = impulseResponse(tank, line2 + 1, 1.0f, 1.0f, deepestModulation);

    REQUIRE_THAT(response.left[line0], WithinULP(0.125f, 4));
    REQUIRE_THAT(response.right[line0], WithinULP(0.125f, 4));
    REQUIRE_THAT(response.left[line2], WithinULP(0.125f, 4));
    REQUIRE_THAT(response.right[line2], WithinULP(-0.125f, 4));
}

TEST_CASE("FDN tank: modulation changes the tail", "[unit][dsp]")
{
    FdnTank still;
    FdnTank modulated;
    still.prepare(specLengths, sampleRate, deepestModulation, modulationRate);
    modulated.prepare(specLengths, sampleRate, deepestModulation, modulationRate);

    const auto length = static_cast<std::size_t>(2.0 * sampleRate);
    const auto stillResponse = impulseResponse(still, length, 1.0f, 2.0f, 0.0f);
    const auto modulatedResponse =
        impulseResponse(modulated, length, 1.0f, 2.0f, deepestModulation);

    REQUIRE(stillResponse.left != modulatedResponse.left);
    REQUIRE(stillResponse.right != modulatedResponse.right);
}

TEST_CASE("FDN tank: the two outputs are different signals", "[unit][dsp]")
{
    FdnTank tank;
    tank.prepare(specLengths, sampleRate, deepestModulation, modulationRate);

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
    poisoned.prepare(shortLengths, sampleRate, 0.0f, modulationRate);
    clean.prepare(shortLengths, sampleRate, 0.0f, modulationRate);

    (void)processSample(poisoned, badInput, 1.0f, 1.0f, 0.0f);
    (void)processSample(clean, 0.0f, 1.0f, 1.0f, 0.0f);
    // The same impulse afterwards must come out the same from both.
    const auto poisonedResponse = impulseResponse(poisoned, 2000, 1.0f, 1.0f);
    const auto cleanResponse = impulseResponse(clean, 2000, 1.0f, 1.0f);

    REQUIRE(poisonedResponse.left == cleanResponse.left);
    REQUIRE(poisonedResponse.right == cleanResponse.right);
}

TEST_CASE("FDN tank: sweeping the size keeps the tail finite and decaying", "[unit][dsp]")
{
    FdnTank tank;
    tank.prepare(specLengths, sampleRate, deepestModulation, modulationRate);
    constexpr float rt60 = 0.5f;

    // One second of noise while the size sweeps down to the minimum and back
    // up, far faster than any tuning move of int_size (SPEC 2.3).
    const auto noise = costalejana::render::whiteNoise(sampleRate, 1.0, 20261218);
    const auto sweepLength = static_cast<std::size_t>(noise.getNumSamples());
    for (std::size_t sample = 0; sample < sweepLength; ++sample)
    {
        const auto phase = static_cast<float>(sample) / static_cast<float>(sweepLength);
        // Written from the minimum up, so that rounding cannot dip below it.
        const auto size = FdnTank::minimumSize +
                          ((1.0f - FdnTank::minimumSize) * std::abs((2.0f * phase) - 1.0f));
        const auto output = processSample(tank, noise.getSample(0, static_cast<int>(sample)), size,
                                          rt60, deepestModulation);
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
        const auto output = processSample(tank, 0.0f, 1.0f, rt60, deepestModulation);
        REQUIRE(std::isfinite(output.left));
        tail.push_back(output.left);
    }
    const auto early = energyBetween(tail, 0.0, 0.1);
    const auto late = energyBetween(tail, 0.9, 1.0);
    REQUIRE(decibels(late / early) < -60.0);
}

TEST_CASE("FDN tank: the feedback of a line already carries its decay gain", "[unit][dsp]")
{
    FdnTank tank;
    tank.prepare(shortLengths, sampleRate, 0.0f, modulationRate);
    constexpr float rt60 = 1.0f;

    // The impulse enters line 0 at 1/sqrt(8) and comes back one line length
    // later, alone: the other lines are longer.
    tank.write(1.0f, {});
    const auto length = static_cast<int>(shortLengths[0]);
    for (int sample = 1; sample < length; ++sample)
    {
        tank.write(0.0f, tank.read(1.0f, rt60, 0.0f, 0.0f).feedback);
    }
    const auto feedback = tank.read(1.0f, rt60, 0.0f, 0.0f).feedback;

    const auto decayGain = std::pow(10.0f, -3.0f * shortLengths[0] / 48000.0f / rt60);
    REQUIRE_THAT(feedback[0], WithinAbs(decayGain / std::sqrt(8.0f), 1e-6));
    for (std::size_t line = 1; line < FdnTank::lineCount; ++line)
    {
        INFO("line " << line);
        REQUIRE_THAT(feedback[line], WithinULP(0.0f, 0));
    }
}

TEST_CASE("FDN tank: a change to one line's feedback spreads over all the lines", "[unit][dsp]")
{
    FdnTank tank;
    tank.prepare(shortLengths, sampleRate, 0.0f, modulationRate);

    // What a processed line 0 would send back, with nothing else in the tank:
    // the matrix must hand every line the same share of it.
    std::array<float, FdnTank::lineCount> feedback{};
    feedback[0] = 1.0f;
    tank.write(0.0f, feedback);

    const auto longest = static_cast<int>(shortLengths.back());
    std::array<float, FdnTank::lineCount> arrived{};
    for (int sample = 1; sample <= longest; ++sample)
    {
        // A long RT60 keeps the decay gains at 1 within the tolerance. Nothing
        // is fed back, so each line gives its share once.
        const auto reading = tank.read(1.0f, 1.0e6f, 0.0f, 0.0f);
        for (std::size_t line = 0; line < FdnTank::lineCount; ++line)
        {
            arrived[line] += reading.feedback[line];
        }
        tank.write(0.0f, {});
    }
    for (std::size_t line = 0; line < FdnTank::lineCount; ++line)
    {
        INFO("line " << line);
        REQUIRE_THAT(arrived[line], WithinAbs(1.0f / std::sqrt(8.0f), 1e-5));
    }
}

TEST_CASE("FDN tank: prepared only after prepare", "[unit][dsp]")
{
    FdnTank tank;
    REQUIRE_FALSE(tank.isPrepared());
    tank.prepare(shortLengths, sampleRate, 0.0f, modulationRate);
    REQUIRE(tank.isPrepared());
}

TEST_CASE("FDN tank: at a hold of 1 the tail neither falls nor dulls", "[unit][dsp]")
{
    // The plugin's size gives fractional lengths, which a hold of 1 must round:
    // read between samples, the white impulse would lose its highs on every
    // trip. Even a long RT60 would lose 25 dB over the 25 s between the
    // windows. Modulation must not matter at a hold of 1 either.
    constexpr float pluginSize = 0.65f;
    constexpr float rt60 = 60.0f;
    const auto modulationDepth = GENERATE(0.0f, deepestModulation);
    FdnTank tank;
    tank.prepare(specLengths, sampleRate, deepestModulation, modulationRate);

    constexpr double seconds = 30.0;
    StereoSignal response;
    for (std::size_t sample = 0; sample < static_cast<std::size_t>(seconds * sampleRate); ++sample)
    {
        const auto reading = tank.read(pluginSize, rt60, modulationDepth, 1.0f);
        tank.write(sample == 0 ? 1.0f : 0.0f, reading.feedback);
        response.left.push_back(reading.output.left);
        response.right.push_back(reading.output.right);
    }

    // Windows of 5 s hold many trips around every line, so the beating
    // between the tank's modes averages out.
    constexpr double windowSeconds = 5.0;
    for (const auto* output : {&response.left, &response.right})
    {
        const auto early = energyBetween(*output, 1.0, 1.0 + windowSeconds);
        const auto late = energyBetween(*output, seconds - windowSeconds, seconds);
        const auto lateHigh = energyBetween(*output, seconds - windowSeconds, seconds) -
                              energyBetween(lowBandOf(*output), seconds - windowSeconds, seconds);
        const auto earlyHigh = early - energyBetween(lowBandOf(*output), 1.0, 1.0 + windowSeconds);
        INFO("modulation depth " << modulationDepth << " samples; late against early: "
                                 << decibels(late / early) << " dB, above 500 Hz "
                                 << decibels(lateHigh / earlyHigh) << " dB");
        CHECK_THAT(decibels(late / early), WithinAbs(0.0, 0.5));
        CHECK_THAT(decibels(lateHigh / earlyHigh), WithinAbs(0.0, 0.5));
    }
}
