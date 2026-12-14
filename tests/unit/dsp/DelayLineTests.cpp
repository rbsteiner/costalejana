#include "dsp/DelayLine.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cstddef>

// Delay line unit tests (SPEC 4.2).

namespace
{

using Catch::Matchers::WithinULP;
using costalejana::dsp::DelayLine;

constexpr std::size_t capacity = 8;

// A distinct, non-zero value for every write, so a read from the wrong slot
// can never match by accident.
[[nodiscard]] float valueOfWrite(std::size_t writeNumber)
{
    return static_cast<float>(writeNumber + 1);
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
