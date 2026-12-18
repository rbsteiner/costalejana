#include "dsp/Allpass.h"
#include "dsp/PreDiffuser.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <numbers>
#include <tuple>
#include <vector>

// Allpass filter and pre-diffusion (SPEC 1.3): they smear the timing of the
// signal and must leave its level at every frequency untouched.

namespace
{

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinULP;
using costalejana::dsp::Allpass;
using costalejana::dsp::PreDiffuser;

// Long enough for every response here to die out: at the highest gain used,
// 0.75, each trip around a delay of at most 61 samples scales by 0.75, and
// 20000 samples hold over 300 trips (below -370 dB).
constexpr std::size_t responseLength = 20000;

// The delays of the pre-diffusion tests: no common factor, as in the plugin.
constexpr std::array<std::size_t, PreDiffuser::stageCount> stageDelays{23, 37, 47, 61};

// Feeds a single 1 followed by silence and returns everything that comes out.
template <typename Filter>
[[nodiscard]] std::vector<float> impulseResponse(Filter& filter, float gain)
{
    std::vector<float> output;
    output.reserve(responseLength);
    for (std::size_t sample = 0; sample < responseLength; ++sample)
    {
        output.push_back(filter.process(sample == 0 ? 1.0f : 0.0f, gain));
    }
    return output;
}

[[nodiscard]] double energyOf(const std::vector<float>& signal)
{
    double energy = 0.0;
    for (const auto value : signal)
    {
        energy += static_cast<double>(value) * static_cast<double>(value);
    }
    return energy;
}

// Level of the response at one frequency (a single DFT bin), the frequency
// given as a fraction of the sample rate. 1 means it passes untouched.
[[nodiscard]] double magnitudeAt(const std::vector<float>& response, double frequency)
{
    std::complex<double> sum = 0.0;
    for (std::size_t sample = 0; sample < response.size(); ++sample)
    {
        const auto phase = -2.0 * std::numbers::pi * frequency * static_cast<double>(sample);
        sum += static_cast<double>(response[sample]) * std::polar(1.0, phase);
    }
    return std::abs(sum);
}

// From very low to just below Nyquist, in fractions of the sample rate.
constexpr std::array frequencies{0.001, 0.01, 0.05, 0.13, 0.25, 0.37, 0.49};

} // namespace

TEST_CASE("Allpass: an impulse comes out as -g, then 1 - g^2 one delay later", "[unit][dsp]")
{
    constexpr std::size_t delay = 7;
    constexpr float gain = 0.6f;
    Allpass filter;
    filter.prepare(delay);

    const auto response = impulseResponse(filter, gain);

    CHECK_THAT(response[0], WithinULP(-gain, 1));
    for (std::size_t sample = 1; sample < delay; ++sample)
    {
        CHECK_THAT(response[sample], WithinULP(0.0f, 0));
    }
    CHECK_THAT(response[delay], WithinAbs(1.0f - (gain * gain), 1e-6));
    // Each later trip around the delay is scaled once more by the gain.
    CHECK_THAT(response[2 * delay], WithinAbs(gain * response[delay], 1e-6));
}

TEST_CASE("Allpass: every frequency passes at the same level", "[unit][dsp]")
{
    const auto gain = GENERATE(0.45f, 0.75f, -0.6f);
    INFO("gain " << gain);
    Allpass filter;
    filter.prepare(13);

    const auto response = impulseResponse(filter, gain);

    CHECK_THAT(energyOf(response), WithinAbs(1.0, 1e-5));
    for (const auto frequency : frequencies)
    {
        INFO("frequency " << frequency << " x sample rate");
        CHECK_THAT(magnitudeAt(response, frequency), WithinAbs(1.0, 1e-4));
    }
}

TEST_CASE("Allpass: reset clears the content", "[unit][dsp]")
{
    Allpass filter;
    filter.prepare(5);
    std::ignore = filter.process(1.0f, 0.5f);

    filter.reset();

    for (std::size_t sample = 0; sample < 20; ++sample)
    {
        CHECK_THAT(filter.process(0.0f, 0.5f), WithinULP(0.0f, 0));
    }
}

TEST_CASE("Pre-diffusion: with gain 0 it is a plain delay of the stages' sum", "[unit][dsp]")
{
    PreDiffuser diffuser;
    diffuser.prepare(stageDelays);

    const auto response = impulseResponse(diffuser, 0.0f);

    constexpr std::size_t totalDelay = 23 + 37 + 47 + 61;
    for (std::size_t sample = 0; sample < 2 * totalDelay; ++sample)
    {
        INFO("sample " << sample);
        CHECK_THAT(response[sample], WithinULP(sample == totalDelay ? 1.0f : 0.0f, 0));
    }
}

TEST_CASE("Pre-diffusion: every frequency passes at the same level", "[unit][dsp]")
{
    const auto gain = GENERATE(0.45f, 0.75f);
    INFO("gain " << gain);
    PreDiffuser diffuser;
    diffuser.prepare(stageDelays);

    const auto response = impulseResponse(diffuser, gain);

    CHECK_THAT(energyOf(response), WithinAbs(1.0, 1e-5));
    for (const auto frequency : frequencies)
    {
        INFO("frequency " << frequency << " x sample rate");
        CHECK_THAT(magnitudeAt(response, frequency), WithinAbs(1.0, 1e-4));
    }
}

TEST_CASE("Pre-diffusion: one impulse comes out spread over many samples", "[unit][dsp]")
{
    // The point of pre-diffusion: no single echo carries most of the energy.
    PreDiffuser diffuser;
    diffuser.prepare(stageDelays);

    const auto response = impulseResponse(diffuser, 0.6f);

    auto largest = 0.0f;
    for (const auto value : response)
    {
        largest = std::max(largest, std::abs(value));
    }
    // The whole response holds energy 1 (previous test); the largest sample
    // holds less than a quarter of it.
    CHECK(static_cast<double>(largest) * static_cast<double>(largest) < 0.25);
}

TEST_CASE("Pre-diffusion: a NaN or Inf input is fed as silence", "[unit][dsp]")
{
    const auto bad =
        GENERATE(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity());
    INFO("bad input " << bad);
    PreDiffuser diffuser;
    diffuser.prepare(stageDelays);

    std::ignore = diffuser.process(bad, 0.6f);

    for (std::size_t sample = 0; sample < responseLength; ++sample)
    {
        INFO("sample " << sample);
        REQUIRE_THAT(diffuser.process(0.0f, 0.6f), WithinULP(0.0f, 0));
    }
}

TEST_CASE("Pre-diffusion: prepared only after prepare", "[unit][dsp]")
{
    PreDiffuser diffuser;
    CHECK_FALSE(diffuser.isPrepared());
    diffuser.prepare(stageDelays);
    CHECK(diffuser.isPrepared());
}
