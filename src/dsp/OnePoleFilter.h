#pragma once

#include <algorithm>
#include <cassert>
#include <cmath>
#include <numbers>

namespace costalejana::dsp
{

// First-order filter (6 dB per octave), as a low-pass or a high-pass. In web
// terms, a moving average with one number of memory: the low-pass output
// follows the input slowly, and the high-pass is what is left over.
//
// The loop chain and the wet output chain (SPEC 1.3) build all their filters
// from it: the fixed high-pass, the two halves of Tone, the low-pass before
// each shifter voice, and the DC blocker, a high-pass at a few Hz.
//
// "Topology-preserving" form: the memory holds a level, not a past output
// scaled by the cutoff, so the cutoff can move at every sample without a
// click. Real-time safe.
class OnePoleFilter
{
public:
    // The number process needs for a cutoff (the frequency that comes out at
    // -3 dB). In (0, 1). Kept apart from the filter so that filters sharing a
    // cutoff compute it once. A cutoff at or above half the sample rate has
    // no meaning: it is held just below.
    [[nodiscard]] static float coefficientFor(float cutoffHz, float sampleRate) noexcept
    {
        assert(cutoffHz > 0.0f && sampleRate > 0.0f);
        constexpr float highestCutoff = 0.49f;
        const auto cutoff = std::min(cutoffHz / sampleRate, highestCutoff);
        const auto warped = std::tan(std::numbers::pi_v<float> * cutoff);
        return warped / (1.0f + warped);
    }

    // Clears the memory.
    void reset() noexcept { memory = 0.0; }

    // One sample through the filter. An instance is either a low-pass or a
    // high-pass: both calls move the same memory on by one sample.
    [[nodiscard]] float lowPass(float input, float coefficient) noexcept
    {
        return static_cast<float>(advance(input, coefficient));
    }

    [[nodiscard]] float highPass(float input, float coefficient) noexcept
    {
        return static_cast<float>(input - advance(input, coefficient));
    }

private:
    // Moves the memory on by one sample and returns the low-pass output.
    [[nodiscard]] double advance(double input, double coefficient) noexcept
    {
        assert(coefficient > 0.0 && coefficient < 1.0);
        const auto step = (input - memory) * coefficient;
        const auto output = memory + step;
        memory = output + step;
        return output;
    }

    // Double, because at a few Hz each step is a tiny fraction of the memory:
    // in float it rounds to nothing before the memory reaches the input, and
    // the DC blocker would let about 1e-4 of a constant through.
    double memory = 0.0;
};

} // namespace costalejana::dsp
