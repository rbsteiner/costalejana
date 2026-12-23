#pragma once

#include "DelayLine.h"
#include "ModulationSource.h"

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
// Line lengths scale with `size` (int_size) and are read with interpolation,
// so they can glide. The odd lines (1, 3, 5, 7) also wander slowly around their
// length, each driven by its own seeded noise, so the tank does not ring at
// fixed resonances. The decay is set as RT60: each line gets the gain that
// makes a signal travelling through it fall by 60 dB in that time, whatever
// its length.
//
// Freeze (SPEC 1.4) takes a hold amount from 0 to 1. At 1 the tank is
// lossless: every loop gain is exactly 1, and every line is read at a whole
// number of samples, unmodulated, because an interpolated read is a gentle
// low-pass that would darken the held pad on every trip. In between, both
// move linearly, so a ramp of the hold amount glides from one to the other.
//
// A sample takes two calls: read() gives the outputs and what each line sends
// back, and write() mixes that with the matrix and stores it. In between, the
// caller may process a line: the shimmer path and the loop chain sit there
// (SPEC 1.3).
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

    struct Reading
    {
        StereoSample output;
        // What each line sends back, its decay gain already applied.
        std::array<float, lineCount> feedback{};
    };

    // Allocates each line for its length at size 1 plus the deepest
    // modulation, both in samples, and clears the content. Every line must
    // stay at least 1 sample long at minimumSize with the deepest modulation.
    // `sampleRate` converts lengths to seconds for the decay and, with
    // `modulationRateHz`, sets the speed of the modulation.
    void prepare(const std::array<float, lineCount>& fullSizeLengthsSamples, double sampleRate,
                 float maximumModulationSamples, float modulationRateHz);

    // Clears the content without allocating.
    void reset() noexcept;

    // False until prepare() has run: processing before that is not allowed.
    [[nodiscard]] bool isPrepared() const noexcept;

    // First half of a sample: the two wet outputs and the feedback of every
    // line. `size` lies in [minimumSize, 1] and scales every line length.
    // `rt60Seconds` is positive. `modulationDepthSamples` lies in [0, the
    // maximum given to prepare()]: how far the odd lines may wander from their
    // length, either way. `hold` lies in [0, 1]: 0 decays at `rt60Seconds`,
    // 1 holds (see above). Moves the modulation on, so call it once per
    // sample.
    [[nodiscard]] Reading read(float size, float rt60Seconds, float modulationDepthSamples,
                               float hold) noexcept;

    // Second half: mixes `feedback` with the matrix and stores it with the
    // input. Processing a line in between must not add energy to it, or the
    // loop may grow for ever. A NaN or infinite input is fed as 0: it would
    // recirculate for ever.
    void write(float input, std::array<float, lineCount> feedback) noexcept;

private:
    std::array<DelayLine, lineCount> lines;
    // One per odd line: modulators[k] drives line 2k + 1.
    std::array<ModulationSource, lineCount / 2> modulators;
    std::array<float, lineCount> fullSizeLengths{};
    float sampleRate = 0.0f;
    float maximumModulation = 0.0f;
};

} // namespace costalejana::dsp
