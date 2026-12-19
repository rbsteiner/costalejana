#pragma once

#include "DelayLine.h"

namespace costalejana::dsp
{

// Two-grain delay-line pitch shifter (SPEC 1.3, D2). The input is written to
// a delay line and read back by two taps whose delay falls steadily, so each
// tap reads faster than the input is written: the signal comes out `ratio`
// times higher. When a tap's delay reaches its minimum it jumps back to the
// maximum and starts a new grain. Each tap is weighted by a Hann window that
// is 0 at the jump, and the second tap runs half a grain behind the first,
// so the two windows always sum to 1 and the jumps are never heard as clicks.
// The grain rate is heard as a slight graininess, which is part of the
// intended sound (product principle 1).
//
// A grain lasts `grainSamples`, whatever the ratio (PROCESS.md, slice 3
// decisions). Over one grain the delay falls by `(ratio - 1) x grainSamples`,
// down to the sample just written: zero latency.
//
// prepare() allocates and must not run on the audio thread. Everything else
// is real-time safe.
class PitchShifter
{
public:
    // Allocates the delay line for the longest grain and the highest ratio
    // that process() will receive, and clears the content. Both are at least
    // 1.
    void prepare(float maximumGrainSamples, float maximumRatio);

    // Clears the content and restarts the grains without allocating.
    void reset() noexcept;

    // One input sample in, one shifted sample out. `ratio` lies in [1, the
    // maximum given to prepare()]: shifting down is not needed (SPEC 1.3
    // intervals). `grainSamples` lies in [1, the maximum given to prepare()].
    // A ratio change moves the read position at once, so it is not
    // click-free: the caller crossfades interval changes (B7, slice 4).
    [[nodiscard]] float process(float input, float ratio, float grainSamples) noexcept;

private:
    DelayLine delayLine;

    // Position of the first tap within its grain, in [0, 1). The second tap
    // is half a grain further on.
    float phase = 0.0f;
};

} // namespace costalejana::dsp
