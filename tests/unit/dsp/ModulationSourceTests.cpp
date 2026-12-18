#include "dsp/ModulationSource.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <vector>

// Modulation source (SPEC 1.3): slow, smoothed, seeded noise that stays in
// [-1, 1] and never moves faster than its rate allows.

namespace
{

using Catch::Matchers::WithinULP;
using costalejana::dsp::ModulationSource;

constexpr double sampleRate = 48000.0;
constexpr float rateHz = 0.3f;

// 20 s at 0.3 Hz: six segments, each with its own random target.
constexpr std::size_t testLength = std::size_t{20} * 48000;

[[nodiscard]] std::vector<float> valuesOf(ModulationSource& source, std::size_t length)
{
    std::vector<float> values;
    values.reserve(length);
    for (std::size_t sample = 0; sample < length; ++sample)
    {
        values.push_back(source.next());
    }
    return values;
}

[[nodiscard]] std::vector<float> valuesFor(std::uint32_t seed)
{
    ModulationSource source;
    source.prepare(sampleRate, rateHz, seed);
    return valuesOf(source, testLength);
}

} // namespace

TEST_CASE("Modulation source: the same seed always gives the same values", "[unit][dsp]")
{
    REQUIRE(valuesFor(12345) == valuesFor(12345));
}

TEST_CASE("Modulation source: different seeds give different values", "[unit][dsp]")
{
    REQUIRE(valuesFor(12345) != valuesFor(67890));
}

TEST_CASE("Modulation source: starts at 0 and repeats itself after reset", "[unit][dsp]")
{
    ModulationSource source;
    source.prepare(sampleRate, rateHz, 12345);
    const auto first = valuesOf(source, testLength);
    source.reset();
    const auto second = valuesOf(source, testLength);

    REQUIRE_THAT(first.front(), WithinULP(0.0f, 0));
    REQUIRE(first == second);
}

TEST_CASE("Modulation source: values stay within [-1, 1] and actually move", "[unit][dsp]")
{
    const auto values = valuesFor(12345);

    float lowest = values.front();
    float highest = values.front();
    for (const auto value : values)
    {
        REQUIRE(value >= -1.0f);
        REQUIRE(value <= 1.0f);
        lowest = std::min(lowest, value);
        highest = std::max(highest, value);
    }
    // Six random targets cannot all sit within a tenth of each other unless
    // the source is stuck.
    REQUIRE(highest - lowest > 0.1f);
}

TEST_CASE("Modulation source: no step is larger than pi * rate / sample rate", "[unit][dsp]")
{
    const auto values = valuesFor(12345);

    // The steepest point of the raised cosine between targets two apart, the
    // widest gap [-1, 1] allows.
    const auto largestStep = static_cast<float>(std::numbers::pi * rateHz / sampleRate);
    for (std::size_t sample = 1; sample < values.size(); ++sample)
    {
        REQUIRE(std::abs(values[sample] - values[sample - 1]) <= largestStep);
    }
}
