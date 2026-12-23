#include "dsp/ParameterSmoother.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cstddef>
#include <vector>

// Smoothing of the parameters and of the Freeze transition.

namespace
{

using Catch::Matchers::WithinAbs;
using costalejana::dsp::ParameterSmoother;

constexpr int rampSamples = 100;

[[nodiscard]] std::vector<float> next(ParameterSmoother& smoother, int count)
{
    std::vector<float> values;
    values.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i)
    {
        values.push_back(smoother.getNextValue());
    }
    return values;
}

[[nodiscard]] ParameterSmoother rampingFromZeroToOne()
{
    ParameterSmoother smoother;
    smoother.reset(rampSamples);
    smoother.setCurrentAndTargetValue(0.0f);
    smoother.setTargetValue(1.0f);
    return smoother;
}

} // namespace

TEST_CASE("Parameter smoother: reaches the target exactly after the ramp and stays", "[unit][dsp]")
{
    auto smoother = rampingFromZeroToOne();
    const auto values = next(smoother, rampSamples + 10);

    CHECK(values[rampSamples - 2] < 1.0f);
    for (int i = rampSamples - 1; i < rampSamples + 10; ++i)
    {
        CHECK_THAT(values[static_cast<std::size_t>(i)], WithinAbs(1.0, 0.0));
    }
}

TEST_CASE("Parameter smoother: from rest, halfway at mid-ramp with flat ends", "[unit][dsp]")
{
    auto smoother = rampingFromZeroToOne();
    const auto values = next(smoother, rampSamples);

    CHECK_THAT(values[(rampSamples / 2) - 1], WithinAbs(0.5, 1e-6));
    // A linear ramp would move 1/100 per sample at both ends; this one starts
    // and ends almost still.
    CHECK(values[0] < 0.01f * 0.1f);
    CHECK(1.0f - values[rampSamples - 2] < 0.01f * 0.1f);
}

TEST_CASE("Parameter smoother: a new target mid-ramp keeps the current value and slope",
          "[unit][dsp]")
{
    auto smoother = rampingFromZeroToOne();
    const auto before = next(smoother, rampSamples / 2);
    const auto lastStep = before.back() - before[before.size() - 2];

    // Further on in the same direction: the motion carries on without a
    // jump in value or speed.
    smoother.setTargetValue(2.0f);
    const auto after = smoother.getNextValue();

    CHECK_THAT(after - before.back(), WithinAbs(lastStep, lastStep * 0.05));
}

TEST_CASE("Parameter smoother: a target that moves every few samples is followed closely",
          "[unit][dsp]")
{
    // Automation: the target climbs 0.001 every 4 samples. A ramp that
    // restarted from rest at every new target would fall far behind.
    ParameterSmoother smoother;
    smoother.reset(rampSamples);
    smoother.setCurrentAndTargetValue(0.0f);
    float target = 0.0f;
    float value = 0.0f;
    for (int block = 0; block < 500; ++block)
    {
        target += 0.001f;
        smoother.setTargetValue(target);
        value = next(smoother, 4).back();
    }

    CHECK_THAT(value, WithinAbs(target, 0.05));
}

TEST_CASE("Parameter smoother: setting the value directly skips the ramp", "[unit][dsp]")
{
    auto smoother = rampingFromZeroToOne();
    smoother.setCurrentAndTargetValue(0.25f);

    CHECK_THAT(smoother.getNextValue(), WithinAbs(0.25, 0.0));
}

TEST_CASE("Parameter smoother: a new ramp length applies to the next ramp", "[unit][dsp]")
{
    constexpr int shorterRamp = 40;
    ParameterSmoother smoother;
    smoother.reset(rampSamples);
    smoother.setCurrentAndTargetValue(0.0f);
    smoother.setRampLength(shorterRamp);
    smoother.setTargetValue(1.0f);
    const auto values = next(smoother, shorterRamp);

    CHECK(values[shorterRamp - 2] < 1.0f);
    CHECK_THAT(values[shorterRamp - 1], WithinAbs(1.0, 0.0));
}

TEST_CASE("Parameter smoother: a new ramp length leaves a running ramp alone", "[unit][dsp]")
{
    auto changed = rampingFromZeroToOne();
    auto unchanged = rampingFromZeroToOne();
    const auto firstHalf = next(changed, rampSamples / 2);
    static_cast<void>(next(unchanged, rampSamples / 2));

    changed.setRampLength(rampSamples * 4);
    const auto changedRest = next(changed, rampSamples);
    const auto unchangedRest = next(unchanged, rampSamples);

    CHECK(firstHalf.back() < 1.0f);
    CHECK(changedRest == unchangedRest);
}
