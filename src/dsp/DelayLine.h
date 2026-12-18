#pragma once

#include <cstddef>
#include <vector>

namespace costalejana::dsp
{

// Fixed-capacity delay line: a circular buffer that remembers the last
// `maximumDelay()` samples written to it. Reads use whole-sample delays, or
// fractional ones interpolated between the two nearest samples (needed when
// the delay moves smoothly: modulation and Space, SPEC 1.3).
//
// prepare() allocates and must not run on the audio thread. Everything else
// is real-time safe.
class DelayLine
{
public:
    // Allocates room for delays of up to `maximumDelaySamples` (at least 1)
    // and clears the content.
    void prepare(std::size_t maximumDelaySamples);

    // Clears the content without allocating.
    void reset() noexcept;

    // Stores one sample; it becomes the sample read at delay 1.
    void write(float sample) noexcept;

    // The sample written `delaySamples` writes ago, with 1 <= delaySamples <=
    // maximumDelay(). Returns 0 for positions not written since the last
    // prepare() or reset().
    [[nodiscard]] float read(std::size_t delaySamples) const noexcept;

    // The signal `delaySamples` writes ago, where the delay may fall between
    // two samples, with 1 <= delaySamples <= maximumDelay() - 1 (the sample
    // after the whole part must exist). Linear interpolation: a weighted mean
    // of the two nearest samples, so it never exceeds either of them and
    // cannot add gain to a feedback loop (PROCESS.md, slice 2 decisions).
    // Whole delays give exactly read(delaySamples).
    [[nodiscard]] float readInterpolated(float delaySamples) const noexcept;

    [[nodiscard]] std::size_t maximumDelay() const noexcept;

private:
    std::vector<float> buffer;

    // Slot the next write goes to. It also holds the oldest sample, the one
    // written maximumDelay() writes ago.
    std::size_t writeIndex = 0;
};

} // namespace costalejana::dsp
