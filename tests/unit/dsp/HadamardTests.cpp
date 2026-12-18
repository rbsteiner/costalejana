#include "dsp/Hadamard.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <cstddef>

// FDN mixing matrix (SPEC 4.2): orthogonal, so energy in equals energy out.

namespace
{

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;
using costalejana::dsp::hadamard8;
using Vector = std::array<float, 8>;

[[nodiscard]] double energyOf(const Vector& values)
{
    double energy = 0.0;
    for (const auto value : values)
    {
        energy += static_cast<double>(value) * static_cast<double>(value);
    }
    return energy;
}

// Column `index` of the matrix: what it makes of a unit vector.
[[nodiscard]] Vector column(std::size_t index)
{
    Vector values{};
    values.at(index) = 1.0f;
    hadamard8(values);
    return values;
}

} // namespace

TEST_CASE("Hadamard: every entry is +/- 1/sqrt(8)", "[unit][dsp]")
{
    const auto expected = 1.0f / std::sqrt(8.0f);
    for (std::size_t index = 0; index < 8; ++index)
    {
        for (const auto entry : column(index))
        {
            INFO("column " << index);
            CHECK_THAT(std::abs(entry), WithinRel(expected, 1e-6f));
        }
    }
}

TEST_CASE("Hadamard: the columns are orthonormal", "[unit][dsp]")
{
    for (std::size_t first = 0; first < 8; ++first)
    {
        for (std::size_t second = 0; second < 8; ++second)
        {
            INFO("columns " << first << " and " << second);
            const auto a = column(first);
            const auto b = column(second);
            double product = 0.0;
            for (std::size_t row = 0; row < 8; ++row)
            {
                product += static_cast<double>(a.at(row)) * static_cast<double>(b.at(row));
            }
            CHECK_THAT(product, WithinAbs(first == second ? 1.0 : 0.0, 1e-6));
        }
    }
}

TEST_CASE("Hadamard: energy in equals energy out", "[unit][dsp]")
{
    // Varied, deterministic vectors: sin() of unrelated arguments.
    for (int trial = 0; trial < 100; ++trial)
    {
        Vector values{};
        for (std::size_t index = 0; index < values.size(); ++index)
        {
            values.at(index) =
                std::sin(static_cast<float>((trial * 8) + static_cast<int>(index)) * 1.7f);
        }
        const auto energyIn = energyOf(values);

        hadamard8(values);

        INFO("trial " << trial);
        CHECK_THAT(energyOf(values), WithinRel(energyIn, 1e-6));
    }
}

TEST_CASE("Hadamard: energy holds over many trips around a loop", "[unit][dsp]")
{
    // In the tank the matrix is applied once per trip. A tiny gain per trip
    // would add up over the thousands of trips of a frozen pad.
    Vector values{0.9f, -0.3f, 0.1f, 0.5f, -0.7f, 0.2f, 0.0f, 0.4f};
    const auto energyIn = energyOf(values);

    for (int trip = 0; trip < 100000; ++trip)
    {
        hadamard8(values);
    }

    CHECK_THAT(energyOf(values), WithinRel(energyIn, 1e-4));
}
