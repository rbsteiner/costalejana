#pragma once

#include <cmath>
#include <numbers>

namespace costalejana::dsp
{

// Moves a value to a new target over a fixed time along an S-curve (half a
// cosine): it leaves the old value and reaches the target with zero slope.
// A linear ramp has slope jumps at both ends, which the click detector sees
// on a low sine (PROCESS.md, slice 1 plan decisions).
//
// Real-time safe; reset() only stores numbers.
class SCurveSmoother
{
public:
    // Ramp length in samples, at least 1. Jumps to the current target.
    void reset(int rampSamples) noexcept
    {
        length = rampSamples > 0 ? rampSamples : 1;
        setCurrentAndTargetValue(target);
    }

    // Jumps without a ramp.
    void setCurrentAndTargetValue(float value) noexcept
    {
        start = value;
        current = value;
        target = value;
        position = length;
    }

    // A new target starts a full ramp from wherever the value is now. The
    // same target again leaves a running ramp alone.
    void setTargetValue(float value) noexcept
    {
        if (std::abs(value - target) > 0.0f)
        {
            start = current;
            target = value;
            position = 0;
        }
    }

    [[nodiscard]] float getNextValue() noexcept
    {
        if (position < length)
        {
            ++position;
            const auto progress = static_cast<float>(position) / static_cast<float>(length);
            const auto shape = 0.5f - (0.5f * std::cos(std::numbers::pi_v<float> * progress));
            current = position < length ? start + ((target - start) * shape) : target;
        }
        return current;
    }

private:
    int length = 1;
    int position = 1;
    float start = 0.0f;
    float current = 0.0f;
    float target = 0.0f;
};

} // namespace costalejana::dsp
