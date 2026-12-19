#include "dsp/LoopSaturation.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <limits>

// Loop saturation unit tests (SPEC 1.3, loop chain).

namespace
{

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinULP;
namespace loopSaturation = costalejana::dsp::loopSaturation;

// Samples from -120 to +20 dBFS, 0.1 dB apart.
constexpr int levelCount = 1401;

[[nodiscard]] float sampleAtLevel(int index)
{
    return std::pow(10.0f, (-120.0f + (0.1f * static_cast<float>(index))) / 20.0f);
}

} // namespace

TEST_CASE("Loop saturation: the output is never louder than the input", "[unit][dsp]")
{
    const auto drive = GENERATE(0.0f, 1e-3f, 0.01f, 0.3f, 1.0f);
    INFO("drive " << drive);

    int louder = 0;
    for (int index = 0; index < levelCount; ++index)
    {
        const auto sample = sampleAtLevel(index);
        louder += loopSaturation::process(sample, drive) > sample ? 1 : 0;
    }
    CHECK(louder == 0);
}

TEST_CASE("Loop saturation: follows tanh(k x) / k on both sides of zero", "[unit][dsp]")
{
    // Reference values worked out apart from the code: tanh(0.3) = 0.2913126
    // and tanh(1) = 0.7615942.
    CHECK_THAT(loopSaturation::process(1.0f, 0.3f), WithinAbs(0.9710420, 1e-6));
    CHECK_THAT(loopSaturation::process(-1.0f, 0.3f), WithinAbs(-0.9710420, 1e-6));
    CHECK_THAT(loopSaturation::process(1.0f, 1.0f), WithinAbs(0.7615942, 1e-6));
    CHECK_THAT(loopSaturation::process(-1.0f, 1.0f), WithinAbs(-0.7615942, 1e-6));
}

TEST_CASE("Loop saturation: drive 0, or almost 0, returns the input unchanged", "[unit][dsp]")
{
    // With the smallest positive drive, k x rounds to 0: the bare formula
    // would give silence.
    const auto drive = GENERATE(0.0f, std::numeric_limits<float>::denorm_min());
    const auto sample = GENERATE(-3.0f, -0.1f, 0.0f, 0.1f, 3.0f);
    CHECK_THAT(loopSaturation::process(sample, drive), WithinULP(sample, 0));
}

TEST_CASE("Loop saturation: quiet samples pass untouched", "[unit][dsp]")
{
    // At -40 dBFS and full drive the curve takes off 0.0003 dB.
    const auto drive = GENERATE(0.3f, 1.0f);
    CHECK_THAT(loopSaturation::process(0.01f, drive), WithinAbs(0.01, 1e-6));
}

TEST_CASE("Loop saturation: no jump where the drive starts to act", "[unit][dsp]")
{
    const auto below = std::nextafter(loopSaturation::smallestDrive, 0.0f);
    const auto difference = loopSaturation::process(1.0f, loopSaturation::smallestDrive) -
                            loopSaturation::process(1.0f, below);
    CHECK_THAT(difference, WithinAbs(0.0, 1e-6));
}
