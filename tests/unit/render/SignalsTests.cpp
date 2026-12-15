#include "render/Signals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

// Generated test signals (SPEC 4.3) that need more than a glance.

namespace
{

using Catch::Matchers::WithinAbs;

constexpr double sampleRate = 48000.0;

} // namespace

TEST_CASE("Fade-in: the gain rises from 0 through 0.5 to 1 and leaves the rest alone",
          "[unit][render]")
{
    // A constant 1 shows the fade gain directly.
    juce::AudioBuffer<float> ones(1, 4800);
    juce::FloatVectorOperations::fill(ones.getWritePointer(0), 1.0f, ones.getNumSamples());

    const auto faded = costalejana::render::fadedIn(ones, sampleRate, 0.05); // 2400 samples

    CHECK_THAT(faded.getSample(0, 0), WithinAbs(0.0, 0.0));
    CHECK_THAT(faded.getSample(0, 1200), WithinAbs(0.5, 1e-6));
    CHECK(faded.getSample(0, 1199) < faded.getSample(0, 1200));
    CHECK_THAT(faded.getSample(0, 2399), WithinAbs(1.0, 1e-5));
    CHECK_THAT(faded.getSample(0, 2400), WithinAbs(1.0, 0.0));
    CHECK_THAT(faded.getSample(0, 4799), WithinAbs(1.0, 0.0));
}
