#pragma once

#include <cstdint>

namespace costalejana::dsp
{

// Slow, smoothed noise in [-1, 1] that moves FDN line lengths a little so the
// tank does not ring at fixed resonances (SPEC 1.3). Every 1 / rate seconds
// a new random target is drawn, and a raised-cosine curve joins the previous
// target to it: the slope is zero at every joint, so the movement has no
// corners.
//
// Deterministic: the same seed always gives the same values, on every
// platform. That is why it has its own generator (xorshift32): the standard
// distributions are implementation-defined.
//
// prepare() must not run on the audio thread. Everything else is real-time
// safe.
class ModulationSource
{
public:
    // `rateHz` sets how often a new target is drawn; `seed` must not be 0
    // (xorshift would stay at 0 for ever). Starts from the beginning.
    void prepare(double sampleRate, float rateHz, std::uint32_t seed);

    // Back to the first value of the seed's sequence.
    void reset() noexcept;

    // The next value, one per sample. The first one after prepare() or
    // reset() is 0, so the lengths do not jump when the tank starts. No two
    // consecutive values differ by more than pi * rate / sampleRate.
    [[nodiscard]] float next() noexcept;

private:
    // Uniform in [-1, 1).
    [[nodiscard]] float randomTarget() noexcept;

    std::uint32_t seed = 1;
    std::uint32_t state = 1;
    float segmentSamples = 1.0f;
    float position = 0.0f;
    float from = 0.0f;
    float to = 0.0f;
};

} // namespace costalejana::dsp
