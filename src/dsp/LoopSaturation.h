#pragma once

#include <algorithm>
#include <cassert>
#include <cmath>

// Soft saturation of the loop chain (SPEC 1.3, D6): `tanh(k x) / k`, where k
// is the drive. Quiet samples pass as they are and loud ones are rounded off,
// more so the higher the drive, which adds warmth. Memoryless.
namespace costalejana::dsp::loopSaturation
{

// Below this drive the curve differs from its input by less than float can
// hold at full scale (the first term lost is (k x)^2 / 3, about 3e-7), so the
// input passes untouched. It also keeps k away from 0, where the formula
// divides by it.
inline constexpr float smallestDrive = 1e-3f;

// `drive` lies in [0, 1] (SPEC 2.3); 0 means no saturation. The output is
// never louder than the input, so it cannot add gain to the loop.
[[nodiscard]] inline float process(float sample, float drive) noexcept
{
    assert(drive >= 0.0f && drive <= 1.0f);
    if (drive < smallestDrive)
    {
        return sample;
    }
    const auto magnitude = std::abs(sample);
    // The curve lies below its input, but rounding can lift a quiet sample by
    // one ulp on every trip; the min stops it.
    const auto saturated = std::min(magnitude, std::tanh(drive * magnitude) / drive);
    // Odd symmetry: both halves of the wave are treated alike, so a symmetric
    // signal gains no DC.
    return std::copysign(saturated, sample);
}

} // namespace costalejana::dsp::loopSaturation
