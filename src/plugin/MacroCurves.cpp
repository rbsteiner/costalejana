#include "MacroCurves.h"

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

} // namespace costalejana::macro
