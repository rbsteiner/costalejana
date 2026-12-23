#pragma once

#include <cmath>

namespace costalejana::dsp
{

// Moves a value to a new target over a fixed time along a cubic Hermite
// curve: it starts from the current value at the current slope and reaches
// the target with zero slope. From rest this is the smoothstep 3p^2 - 2p^3,
// which has no slope jump at either end (a linear ramp has two, and the click
// detector sees them on a low sine). Keeping the slope when the target moves
// matters under automation, where the target changes every block: restarting
// from rest each time would make the value lag more the smaller the blocks
// (PROCESS.md, slice 1 plan decisions).
//
// The curve can overshoot the target on a sharp reversal; callers clamp the
// value where that matters. Real-time safe; reset() only stores numbers.
class ParameterSmoother
{
public:
    // Ramp length in samples, at least 1. Jumps to the current target.
    void reset(int rampSamples) noexcept
    {
        setRampLength(rampSamples);
        length = nextLength;
        setCurrentAndTargetValue(target);
    }

    // Length in samples, at least 1, of the ramps started from now on. A
    // running ramp keeps its own length: changing it halfway would jump. For
    // a ramp time that depends on another parameter (Freeze, SPEC 1.4).
    void setRampLength(int rampSamples) noexcept { nextLength = rampSamples > 0 ? rampSamples : 1; }

    // Jumps without a ramp.
    void setCurrentAndTargetValue(float value) noexcept
    {
        start = value;
        startSlope = 0.0f;
        previous = value;
        current = value;
        target = value;
        position = length;
    }

    // A new target starts a ramp from the current value and slope. The same
    // target again leaves a running ramp alone.
    void setTargetValue(float value) noexcept
    {
        if (std::abs(value - target) > 0.0f)
        {
            length = nextLength;
            start = current;
            startSlope = current - previous;
            target = value;
            position = 0;
        }
    }

    [[nodiscard]] float getNextValue() noexcept
    {
        previous = current;
        if (position < length)
        {
            ++position;
            current = position < length
                          ? curveAt(static_cast<float>(position) / static_cast<float>(length))
                          : target;
        }
        return current;
    }

private:
    // Hermite basis at progress p in [0, 1]: start value, start slope (per
    // sample, scaled to the ramp) and target, with zero slope at the target.
    [[nodiscard]] float curveAt(float p) const noexcept
    {
        const auto p2 = p * p;
        const auto p3 = p2 * p;
        const auto fromStart = (2.0f * p3) - (3.0f * p2) + 1.0f;
        const auto fromSlope = p3 - (2.0f * p2) + p;
        const auto toTarget = (3.0f * p2) - (2.0f * p3);
        return (start * fromStart) + (startSlope * static_cast<float>(length) * fromSlope) +
               (target * toTarget);
    }

    int length = 1;
    int nextLength = 1;
    int position = 1;
    float start = 0.0f;
    float startSlope = 0.0f;
    float previous = 0.0f;
    float current = 0.0f;
    float target = 0.0f;
};

} // namespace costalejana::dsp
