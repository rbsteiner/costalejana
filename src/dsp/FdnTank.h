#pragma once

#include "DelayLine.h"

#include <array>
#include <cstddef>

namespace costalejana::dsp
{

// The reverb tank (SPEC 1.3): a feedback delay network of 8 delay lines.
// Every sample, the lines are read, each one scaled by its own decay gain,
// mixed together with the Hadamard matrix and written back with the input.
// The mixing spreads every echo over all the lines, which is what turns a
// handful of echoes into a dense tail.
//
// Line lengths scale with `size` (Space) and are read with interpolation, so
// they can glide. The decay is set as RT60: each line gets the gain that
// makes a signal travelling through it fall by 60 dB in that time, whatever
// its length.
//
// prepare() allocates and must not run on the audio thread. Everything else
// is real-time safe.
class FdnTank
{
public:
    static constexpr std::size_t lineCount = 8;

    // Smallest size accepted, the bottom of the int_size range (SPEC 2.3).
    static constexpr float minimumSize = 0.15f;

    struct StereoSample
    {
        float left = 0.0f;
        float right = 0.0f;
    };

    // Allocates each line for its length at size 1, in samples (at least
    // 1 / minimumSize each, so that every size keeps it at 1 sample or more),
    // and clears the content. `sampleRate` converts lengths to seconds for
    // the decay.
    void prepare(const std::array<float, lineCount>& fullSizeLengthsSamples, double sampleRate);

    // Clears the content without allocating.
    void reset() noexcept;

    // False until prepare() has run: processing before that is not allowed.
    [[nodiscard]] bool isPrepared() const noexcept;

    // One input sample in, the two wet outputs out. `size` lies in
    // [minimumSize, 1] and scales every line length. `rt60Seconds` is
    // positive. A NaN or infinite input is fed as 0: it would recirculate
    // for ever.
    [[nodiscard]] StereoSample process(float input, float size, float rt60Seconds) noexcept;

private:
    std::array<DelayLine, lineCount> lines;
    std::array<float, lineCount> fullSizeLengths{};
    float sampleRate = 0.0f;
};

} // namespace costalejana::dsp
