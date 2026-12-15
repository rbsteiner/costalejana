#include "dsp/FeedbackDelay.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <cstddef>
#include <vector>

// Feedback delay: the comb at the heart of the slice 1 wet path.

namespace
{

using Catch::Matchers::WithinRel;
using costalejana::dsp::FeedbackDelay;

// Feeds a single 1 followed by silence and returns everything that comes out.
[[nodiscard]] std::vector<float> impulseResponse(FeedbackDelay& delay, float loopGain,
                                                 std::size_t length)
{
    std::vector<float> output;
    output.reserve(length);
    for (std::size_t sample = 0; sample < length; ++sample)
    {
        output.push_back(delay.process(sample == 0 ? 1.0f : 0.0f, loopGain));
    }
    return output;
}

} // namespace

TEST_CASE("Feedback delay: an impulse comes back as echoes of 1, g, g^2 one delay apart",
          "[unit][dsp]")
{
    constexpr std::size_t delaySamples = 7;
    constexpr int echoes = 4;
    const auto loopGain = GENERATE(0.0f, 0.5f, 0.9f);
    INFO("loop gain " << loopGain);

    FeedbackDelay delay;
    delay.prepare(16);
    delay.setDelay(delaySamples);
    const auto output = impulseResponse(delay, loopGain, (echoes * delaySamples) + 1);

    for (std::size_t sample = 0; sample < output.size(); ++sample)
    {
        INFO("sample " << sample);
        const auto isEcho = sample > 0 && sample % delaySamples == 0;
        if (isEcho)
        {
            const auto echo = sample / delaySamples; // 1 for the first echo
            const auto trip = static_cast<float>(echo - 1);
            CHECK_THAT(output[sample], WithinRel(std::pow(loopGain, trip), 1e-6f));
        }
        else
        {
            CHECK_THAT(output[sample], WithinRel(0.0f, 0.0f));
        }
    }
}

TEST_CASE("Feedback delay: reset clears the loop", "[unit][dsp]")
{
    FeedbackDelay delay;
    delay.prepare(8);
    delay.setDelay(5);
    std::ignore = impulseResponse(delay, 0.9f, 3);

    delay.reset();
    const auto output = impulseResponse(delay, 0.9f, 20);

    // Only the new impulse comes out: 1 at the delay, 0.9 one trip later.
    CHECK_THAT(output[5], WithinRel(1.0f, 1e-6f));
    CHECK_THAT(output[10], WithinRel(0.9f, 1e-6f));
    CHECK_THAT(output[3], WithinRel(0.0f, 0.0f));
}
