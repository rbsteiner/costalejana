#include "MacroCurves.h"

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>

namespace costalejana::macro
{

float evaluate(std::span<const Breakpoint> curve, float macroValue) noexcept
{
    assert(!curve.empty());

    // Written as "not above" so that NaN, which fails every comparison, also
    // lands here instead of running through the interpolation.
    if (!(macroValue > curve.front().macro))
    {
        return curve.front().value;
    }

    for (std::size_t upper = 1; upper < curve.size(); ++upper)
    {
        if (macroValue <= curve[upper].macro)
        {
            const Breakpoint& from = curve[upper - 1];
            const Breakpoint& to = curve[upper];
            const float position = (macroValue - from.macro) / (to.macro - from.macro);
            // std::lerp returns `to.value` exactly at position 1, so each
            // breakpoint is hit without rounding error.
            return std::lerp(from.value, to.value, position);
        }
    }

    return curve.back().value;
}

float wetGainDb(float space, float shimmer) noexcept
{
    // The gain along Space at each row's Shimmer, as a curve along Shimmer.
    std::array<Breakpoint, wetGainTable.size()> alongShimmer{};
    for (std::size_t row = 0; row < wetGainTable.size(); ++row)
    {
        alongShimmer[row] = {
            .macro = wetGainTable[row].shimmer,
            .value = evaluate(wetGainTable[row].spaceToGainDb, space),
        };
    }
    return evaluate(alongShimmer, shimmer);
}

} // namespace costalejana::macro
