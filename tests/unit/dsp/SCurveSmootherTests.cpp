#include "dsp/SCurveSmoother.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cstddef>
#include <vector>

// S-curve smoothing of the loop gain and Mix.

namespace
{

using Catch::Matchers::WithinAbs;
using costalejana::dsp::SCurveSmoother;

constexpr int rampSamples = 100;

[[nodiscard]] std::vector<float> next(SCurveSmoother& smoother, int count)
{
    std::vector<float> values;
    values.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i)
    {
        values.push_back(smoother.getNextValue());
    }
    return values;
}

[[nodiscard]] SCurveSmoother rampingFromZeroToOne()
{
    SCurveSmoother smoother;
    smoother.reset(rampSamples);
    smoother.setCurrentAndTargetValue(0.0f);
    smoother.setTargetValue(1.0f);
    return smoother;
}

} // namespace

TEST_CASE("S-curve smoother: reaches the target exactly after the ramp and stays", "[unit][dsp]")
{
    auto smoother = rampingFromZeroToOne();
    const auto values = next(smoother, rampSamples + 10);

    CHECK(values[rampSamples - 2] < 1.0f);
    for (int i = rampSamples - 1; i < rampSamples + 10; ++i)
    {
        CHECK_THAT(values[static_cast<std::size_t>(i)], WithinAbs(1.0, 0.0));
    }
}

TEST_CASE("S-curve smoother: halfway at mid-ramp, with flat ends", "[unit][dsp]")
{
    auto smoother = rampingFromZeroToOne();
    const auto values = next(smoother, rampSamples);

    CHECK_THAT(values[(rampSamples / 2) - 1], WithinAbs(0.5, 1e-6));
    // A linear ramp would move 1/100 per sample at both ends; the S-curve
    // starts and ends almost still.
    CHECK(values[0] < 0.01f * 0.1f);
    CHECK(1.0f - values[rampSamples - 2] < 0.01f * 0.1f);
}

TEST_CASE("S-curve smoother: a new target mid-ramp continues from the current value", "[unit][dsp]")
{
    auto smoother = rampingFromZeroToOne();
    const auto before = next(smoother, rampSamples / 2).back();

    smoother.setTargetValue(0.0f);
    const auto after = smoother.getNextValue();

    CHECK_THAT(after, WithinAbs(before, 0.01));
}

TEST_CASE("S-curve smoother: setting the value directly skips the ramp", "[unit][dsp]")
{
    auto smoother = rampingFromZeroToOne();
    smoother.setCurrentAndTargetValue(0.25f);

    CHECK_THAT(smoother.getNextValue(), WithinAbs(0.25, 0.0));
}
