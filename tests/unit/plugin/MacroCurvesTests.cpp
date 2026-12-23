#include "plugin/MacroCurves.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <limits>
#include <span>

// Macro curve unit tests (SPEC 4.2): interpolation hits every breakpoint
// exactly and is monotonic where the table is monotonic.

namespace
{

using Catch::Matchers::WithinRel;
using Catch::Matchers::WithinULP;
using costalejana::macro::Breakpoint;
using costalejana::macro::evaluate;
using costalejana::macro::shimmerToAmount;
using costalejana::macro::spaceToDecaySeconds;
using costalejana::macro::spaceToDiffusion;
using costalejana::macro::spaceToFreezeSeconds;
using costalejana::macro::spaceToModulationDepthMs;
using costalejana::macro::toneToHighCutHz;
using costalejana::macro::toneToLowCutHz;
using costalejana::macro::wetGainDb;
using costalejana::macro::wetGainTable;

} // namespace

TEST_CASE("Macro curves: Space to decay hits every breakpoint exactly", "[unit][macro]")
{
    for (const auto& [macro, value] : spaceToDecaySeconds)
    {
        INFO("Space " << macro);
        CHECK_THAT(evaluate(spaceToDecaySeconds, macro), WithinULP(value, 0));
    }
}

TEST_CASE("Macro curves: every other curve hits every breakpoint", "[unit][macro]")
{
    const std::array<std::span<const Breakpoint>, 6> curves{
        spaceToDiffusion, spaceToModulationDepthMs, spaceToFreezeSeconds,
        shimmerToAmount,  toneToLowCutHz,           toneToHighCutHz,
    };
    for (const auto& curve : curves)
    {
        for (const auto& [macro, value] : curve)
        {
            INFO("macro " << macro << ", value " << value);
            CHECK_THAT(evaluate(curve, macro), WithinULP(value, 0));
        }
    }
}

TEST_CASE("Macro curves: breakpoints are hit exactly even where float rounding would miss",
          "[unit][macro]")
{
    // From 20 to 0.3, the textbook a + t * (b - a) at t = 1 gives 0.29999924
    // in float, not 0.3. A falling curve like this one (a high value before a
    // low one) can appear in any future table.
    constexpr std::array falling{
        Breakpoint{.macro = 0.0f, .value = 20.0f},
        Breakpoint{.macro = 1.0f, .value = 0.3f},
    };

    CHECK_THAT(evaluate(falling, 1.0f), WithinULP(0.3f, 0));
}

TEST_CASE("Macro curves: Space to decay is linear between breakpoints", "[unit][macro]")
{
    // Halfway between Space 0 (0.8 s) and 0.25 (2.5 s), and between 0.75
    // (15 s) and 1 (60 s).
    CHECK_THAT(evaluate(spaceToDecaySeconds, 0.125f), WithinRel(1.65f, 1e-6f));
    CHECK_THAT(evaluate(spaceToDecaySeconds, 0.875f), WithinRel(37.5f, 1e-6f));
}

TEST_CASE("Macro curves: Space to decay never decreases", "[unit][macro]")
{
    constexpr int steps = 1000;
    float previous = evaluate(spaceToDecaySeconds, 0.0f);
    for (int step = 1; step <= steps; ++step)
    {
        const float space = static_cast<float>(step) / steps;
        const float decay = evaluate(spaceToDecaySeconds, space);
        INFO("Space " << space);
        CHECK(decay >= previous);
        previous = decay;
    }
}

TEST_CASE("Macro curves: Shimmer and Tone never decrease", "[unit][macro]")
{
    constexpr int steps = 1000;
    const std::array<std::span<const Breakpoint>, 3> curves{
        shimmerToAmount,
        toneToLowCutHz,
        toneToHighCutHz,
    };
    for (const auto& curve : curves)
    {
        float previous = evaluate(curve, 0.0f);
        for (int step = 1; step <= steps; ++step)
        {
            const float macroValue = static_cast<float>(step) / steps;
            const float value = evaluate(curve, macroValue);
            INFO("macro " << macroValue << ", first value " << curve.front().value);
            CHECK(value >= previous);
            previous = value;
        }
    }
}

TEST_CASE("Macro curves: values outside the table hold the end values", "[unit][macro]")
{
    const float first = spaceToDecaySeconds.front().value;
    const float last = spaceToDecaySeconds.back().value;

    CHECK_THAT(evaluate(spaceToDecaySeconds, -1.0f), WithinULP(first, 0));
    CHECK_THAT(evaluate(spaceToDecaySeconds, 2.0f), WithinULP(last, 0));
    CHECK_THAT(evaluate(spaceToDecaySeconds, std::numeric_limits<float>::quiet_NaN()),
               WithinULP(first, 0));
}

TEST_CASE("Auto gain: every cell of the table is hit exactly", "[unit][macro]")
{
    for (const auto& row : wetGainTable)
    {
        for (const auto& [space, gain] : row.spaceToGainDb)
        {
            INFO("Shimmer " << row.shimmer << ", Space " << space);
            CHECK_THAT(wetGainDb(space, row.shimmer), WithinULP(gain, 0));
        }
    }
}

TEST_CASE("Auto gain: between cells the gain is bilinear", "[unit][macro]")
{
    // Halfway between Space 0 and 0.25 and between Shimmer 0 and 0.5: the
    // mean of the four surrounding cells.
    const auto& low = wetGainTable[0].spaceToGainDb;
    const auto& high = wetGainTable[1].spaceToGainDb;
    const auto expected = (low[0].value + low[1].value + high[0].value + high[1].value) / 4.0f;

    CHECK_THAT(wetGainDb(0.125f, 0.25f), WithinRel(expected, 1e-5f));
}

TEST_CASE("Auto gain: outside the table the end values hold", "[unit][macro]")
{
    const auto& first = wetGainTable.front().spaceToGainDb;
    const auto& last = wetGainTable.back().spaceToGainDb;

    CHECK_THAT(wetGainDb(-1.0f, -1.0f), WithinULP(first.front().value, 0));
    CHECK_THAT(wetGainDb(2.0f, 2.0f), WithinULP(last.back().value, 0));
    CHECK_THAT(
        wetGainDb(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::quiet_NaN()),
        WithinULP(first.front().value, 0));
}
