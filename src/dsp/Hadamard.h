#pragma once

#include <array>
#include <cstddef>
#include <numbers>

namespace costalejana::dsp
{

// Mixing matrix of the FDN tank (SPEC 1.3): the 8x8 Hadamard matrix, scaled
// by 1/sqrt(8) so that it is orthogonal. Every output is a +/- mix of all
// eight inputs, and the total energy is preserved exactly (up to float
// rounding): with unity loop gain nothing is lost or gained on each trip,
// which is what makes Freeze stable by construction.
//
// Computed with the fast Walsh-Hadamard transform: three rounds of sums and
// differences of pairs instead of a full matrix multiplication (24 additions
// instead of 64 multiply-adds).
inline void hadamard8(std::array<float, 8>& values) noexcept
{
    for (std::size_t span = 1; span < values.size(); span *= 2)
    {
        for (std::size_t start = 0; start < values.size(); start += 2 * span)
        {
            for (std::size_t index = start; index < start + span; ++index)
            {
                const auto sum = values[index] + values[index + span];
                const auto difference = values[index] - values[index + span];
                values[index] = sum;
                values[index + span] = difference;
            }
        }
    }
    // 1 / sqrt(8)
    constexpr float scale = 1.0f / (2.0f * std::numbers::sqrt2_v<float>);
    for (auto& value : values)
    {
        value *= scale;
    }
}

} // namespace costalejana::dsp
