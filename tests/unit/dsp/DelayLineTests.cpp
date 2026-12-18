#include "dsp/DelayLine.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <cstddef>
#include <vector>

// Delay line unit tests (SPEC 4.2).

namespace
{

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinULP;
using costalejana::dsp::DelayLine;

constexpr std::size_t capacity = 8;

// A distinct, non-zero value for every write, so a read from the wrong slot
// can never match by accident.
[[nodiscard]] float valueOfWrite(std::size_t writeNumber)
{
    return static_cast<float>(writeNumber + 1);
}

// Delays from 1 to capacity - 1 (the range readInterpolated accepts), in
// steps of 1 / stepsPerSample. Counted with an integer so float rounding
// cannot add or drop a step.
[[nodiscard]] std::vector<float> fractionalDelays(std::size_t stepsPerSample)
{
    std::vector<float> delays;
    const auto steps = (capacity - 2) * stepsPerSample;
    for (std::size_t step = 0; step <= steps; ++step)
    {
        delays.push_back(1.0f + (static_cast<float>(step) / static_cast<float>(stepsPerSample)));
    }
    return delays;
}

} // namespace

// The delay line only stores and returns samples, so reads must match exactly
// (zero ULP, units in the last place).

TEST_CASE("Delay line: reading at delay N returns the sample written N writes earlier",
          "[unit][dsp]")
{
    DelayLine line;
    line.prepare(capacity);
    REQUIRE(line.maximumDelay() == capacity);

    // Three times the capacity, so the circular buffer wraps around twice.
    constexpr std::size_t writes = 3 * capacity;
    for (std::size_t written = 0; written < writes; ++written)
    {
        line.write(valueOfWrite(written));

        for (std::size_t delay = 1; delay <= capacity; ++delay)
        {
            INFO("after write " << written << ", delay " << delay);
            const float expected = delay <= written + 1 ? valueOfWrite(written + 1 - delay) : 0.0f;
            CHECK_THAT(line.read(delay), WithinULP(expected, 0));
        }
    }
}

TEST_CASE("Delay line: prepare and reset clear the content", "[unit][dsp]")
{
    DelayLine line;
    line.prepare(capacity);
    for (std::size_t written = 0; written < capacity + 3; ++written)
    {
        line.write(valueOfWrite(written));
    }

    SECTION("reset")
    {
        line.reset();
    }
    SECTION("prepare again")
    {
        line.prepare(capacity);
    }

    for (std::size_t delay = 1; delay <= capacity; ++delay)
    {
        INFO("delay " << delay);
        CHECK_THAT(line.read(delay), WithinULP(0.0f, 0));
    }

    // After clearing, delays count from the first new write again.
    line.write(42.0f);
    CHECK_THAT(line.read(1), WithinULP(42.0f, 0));
    CHECK_THAT(line.read(2), WithinULP(0.0f, 0));
}

TEST_CASE("Delay line: an interpolated read at a whole delay equals the plain read", "[unit][dsp]")
{
    DelayLine line;
    line.prepare(capacity);
    for (std::size_t written = 0; written < 2 * capacity; ++written)
    {
        line.write(valueOfWrite(written));
    }

    for (std::size_t delay = 1; delay < capacity; ++delay)
    {
        INFO("delay " << delay);
        CHECK_THAT(line.readInterpolated(static_cast<float>(delay)),
                   WithinULP(line.read(delay), 0));
    }
}

TEST_CASE("Delay line: an interpolated read between two samples weights them by distance",
          "[unit][dsp]")
{
    DelayLine line;
    line.prepare(capacity);
    // Delay 1 holds 10 and delay 2 holds 30.
    line.write(30.0f);
    line.write(10.0f);

    CHECK_THAT(line.readInterpolated(1.25f), WithinAbs(15.0f, 1e-5));
    CHECK_THAT(line.readInterpolated(1.5f), WithinAbs(20.0f, 1e-5));
    CHECK_THAT(line.readInterpolated(1.75f), WithinAbs(25.0f, 1e-5));
}

TEST_CASE("Delay line: interpolated reads move continuously as the delay moves", "[unit][dsp]")
{
    // A ramp written into the line reads back as a ramp in the delay: each
    // write is one more than the last, so the value at a delay d is linear in
    // d, and a small step in the delay may only change it by that step.
    DelayLine line;
    line.prepare(capacity);
    for (std::size_t written = 0; written < capacity; ++written)
    {
        line.write(valueOfWrite(written));
    }

    constexpr std::size_t stepsPerSample = 100;
    constexpr float step = 1.0f / static_cast<float>(stepsPerSample);
    const auto delays = fractionalDelays(stepsPerSample);
    for (std::size_t index = 1; index < delays.size(); ++index)
    {
        INFO("delay " << delays[index]);
        const auto change =
            line.readInterpolated(delays[index]) - line.readInterpolated(delays[index - 1]);
        CHECK_THAT(change, WithinAbs(-step, 1e-4));
    }
}

TEST_CASE("Delay line: an interpolated read never exceeds its two neighbours", "[unit][dsp]")
{
    // The property that keeps a feedback loop from gaining level through the
    // interpolator (PROCESS.md, slice 2 decisions).
    DelayLine line;
    line.prepare(capacity);
    // Alternating full-scale samples: the worst case for any interpolator
    // that overshoots.
    for (std::size_t written = 0; written < capacity; ++written)
    {
        line.write(written % 2 == 0 ? 1.0f : -1.0f);
    }

    for (const auto delay : fractionalDelays(20))
    {
        INFO("delay " << delay);
        CHECK(std::abs(line.readInterpolated(delay)) <= 1.0f);
    }
}
