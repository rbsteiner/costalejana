#include "dsp/LoopGain.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>

// Loop gain derived from RT60 (SPEC 2.3), the basis of decay and of S3.

namespace
{

using costalejana::dsp::loopGainForDecay;

// -60 dB as an amplitude ratio.
constexpr double minus60Decibels = 1e-3;

} // namespace

TEST_CASE("Loop gain: the signal falls 60 dB after RT60 seconds of trips", "[unit][dsp]")
{
    // A slice 1 loop length and the Space anchors of int_decay (SPEC 2.4).
    const auto loopSeconds = GENERATE(0.001f, 0.097f, 0.3f);
    const auto rt60Seconds = GENERATE(0.8f, 2.5f, 6.0f, 15.0f, 60.0f);
    INFO("loop " << loopSeconds << " s, RT60 " << rt60Seconds << " s");

    const double gain = loopGainForDecay(loopSeconds, rt60Seconds);
    const double tripsInRt60 = static_cast<double>(rt60Seconds) / loopSeconds;

    // Rounding the gain to float leaves an error that grows with the number of
    // trips: at most 1.6e-3 relative here (1 ms loop, 60 s RT60, 60,000 trips).
    CHECK_THAT(std::pow(gain, tripsInRt60), Catch::Matchers::WithinRel(minus60Decibels, 5e-3));
}

TEST_CASE("Loop gain: always below one, so the loop decays", "[unit][dsp]")
{
    // Extremes: the shortest loop with the longest decay is the closest to 1.
    const auto loopSeconds = GENERATE(1e-5f, 0.097f, 0.3f);
    const auto rt60Seconds = GENERATE(0.8f, 60.0f);
    INFO("loop " << loopSeconds << " s, RT60 " << rt60Seconds << " s");

    const float gain = loopGainForDecay(loopSeconds, rt60Seconds);

    CHECK(gain > 0.0f);
    CHECK(gain < 1.0f);
}

TEST_CASE("Loop gain: a longer decay gives a higher gain", "[unit][dsp]")
{
    CHECK(loopGainForDecay(0.097f, 0.8f) < loopGainForDecay(0.097f, 2.5f));
    CHECK(loopGainForDecay(0.097f, 15.0f) < loopGainForDecay(0.097f, 60.0f));
}
