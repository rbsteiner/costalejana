#pragma once

#include "OnePoleFilter.h"

namespace costalejana::dsp
{

// The fixed high-pass followed by the Tone tilt, a low cut and a high cut that
// move together (SPEC 1.3). The same filters run in two places: in the loop
// chain, where they shape how the tail evolves, and on each wet output, where
// they set its colour. No stage adds energy, so it is safe inside the loop,
// although a filter can raise a peak.
// Real-time safe.
class ToneFilter
{
public:
    // One per cutoff, from OnePoleFilter::coefficientFor. Every instance
    // shares them, so the caller computes them once per sample.
    struct Coefficients
    {
        float fixedHighPass = 0.0f;
        float lowCut = 0.0f;
        float highCut = 0.0f;
    };

    // Clears the memory.
    void reset() noexcept
    {
        fixedHighPass.reset();
        lowCut.reset();
        highCut.reset();
    }

    [[nodiscard]] float process(float input, const Coefficients& coefficients) noexcept
    {
        const auto withoutRumble = fixedHighPass.highPass(input, coefficients.fixedHighPass);
        const auto withoutLows = lowCut.highPass(withoutRumble, coefficients.lowCut);
        return highCut.lowPass(withoutLows, coefficients.highCut);
    }

private:
    OnePoleFilter fixedHighPass;
    OnePoleFilter lowCut;
    OnePoleFilter highCut;
};

} // namespace costalejana::dsp
