#include "dsp/SoftLimiter.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <limits>

// Wet soft limiter (S2).

namespace
{

using Catch::Matchers::WithinAbs;
namespace softLimiter = costalejana::dsp::softLimiter;

[[nodiscard]] float decibels(float gain)
{
    return 20.0f * std::log10(gain);
}

} // namespace

TEST_CASE("Soft limiter: knee at -6 dBFS and ceiling at -0.1 dBFS", "[unit][dsp]")
{
    CHECK_THAT(decibels(softLimiter::knee), WithinAbs(-6.0, 1e-5));
    CHECK_THAT(decibels(softLimiter::ceiling), WithinAbs(-0.1, 1e-5));
}

TEST_CASE("Soft limiter: below the knee the signal passes untouched", "[unit][dsp]")
{
    for (int step = -100; step <= 100; ++step)
    {
        const auto sample = softLimiter::knee * static_cast<float>(step) / 100.0f;
        CHECK_THAT(softLimiter::process(sample), WithinAbs(sample, 0.0));
    }
}

TEST_CASE("Soft limiter: leaves the knee with slope 1, without a corner", "[unit][dsp]")
{
    constexpr float step = 1e-3f;
    const auto slope = (softLimiter::process(softLimiter::knee + step) - softLimiter::knee) / step;

    CHECK_THAT(slope, WithinAbs(1.0, 0.01));
}

TEST_CASE("Soft limiter: above the knee it rises steadily and stays under the ceiling",
          "[unit][dsp]")
{
    float previous = softLimiter::process(softLimiter::knee);
    for (int step = 1; step < 800; ++step)
    {
        const auto sample = softLimiter::knee + (0.01f * static_cast<float>(step));
        const auto limited = softLimiter::process(sample);
        INFO("input " << sample);
        CHECK(limited >= previous);
        CHECK(limited <= softLimiter::ceiling);
        CHECK(limited < sample);
        previous = limited;
    }
}

TEST_CASE("Soft limiter: huge inputs approach the ceiling without passing it", "[unit][dsp]")
{
    for (const auto huge : {1e3f, 1e30f, std::numeric_limits<float>::infinity()})
    {
        INFO("input " << huge);
        CHECK(softLimiter::process(huge) <= softLimiter::ceiling);
        CHECK(softLimiter::process(huge) > softLimiter::ceiling - 1e-6f);
    }
}

TEST_CASE("Soft limiter: negative peaks mirror positive ones", "[unit][dsp]")
{
    for (const auto sample : {0.3f, 0.6f, 0.9f, 1.5f, 10.0f})
    {
        INFO("input " << sample);
        CHECK_THAT(softLimiter::process(-sample), WithinAbs(-softLimiter::process(sample), 0.0));
    }
}
