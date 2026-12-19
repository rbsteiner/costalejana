#pragma once

#include "DelayLine.h"

#include <array>
#include <cstddef>

namespace costalejana::dsp
{

// Two-grain delay-line pitch shifter with phase-aligned grain restarts (SPEC
// 1.3, D2). The input is written to a delay line and read back by two taps
// whose delay falls steadily, so each tap reads faster than the input is
// written: the signal comes out `ratio` times higher. When a tap's delay
// reaches its minimum it jumps back up and starts a new grain. Each tap is
// weighted by a Hann window that is 0 at the jump, and the second tap runs
// half a grain behind the first, so the two windows always sum to 1.
//
// A plain restart joins two copies of the input whose phases do not match,
// which detunes and warbles a steady tone (PROCESS.md, slice 3). So each
// restart is moved a little later, by up to about `maximumExtraSamples`, to
// where the recent input best matches itself at the distance the two taps
// will have: the crossfade then joins two copies in phase. The search for a
// tap's next restart runs during the half grain before it, a fixed number of
// candidate offsets per sample, so it never causes a burst of work.
//
// A grain lasts `grainSamples`, whatever the ratio. Over one grain the delay
// falls by `(ratio - 1) x grainSamples`, down to the sample just written plus
// that grain's extra delay (0 to maximumExtraSamples + 1): no reported
// latency, a small variable one on the shifted signal only.
//
// prepare() allocates and must not run on the audio thread. Everything else
// is real-time safe.
class PitchShifter
{
public:
    // The shortest grain accepted. A search has half a grain to finish, so the
    // shorter the grain, the more work per sample: this bounds it (2 lags per
    // sample at 48 kHz, 3 at 96 kHz, with a 15 ms search). It is only a safety
    // limit, below the SPEC 2.3 range (30 to 150 ms, so at least 1323 samples
    // at 44.1 kHz): the caller keeps the grain inside that range.
    static constexpr float minimumGrainSamples = 1024.0f;

    // Allocates for the longest grain (at least minimumGrainSamples) and the
    // highest ratio (at least 1) that process() will receive, the number of
    // whole lags each restart search tries beyond the first
    // (`maximumExtraSamples`: a restart's extra delay stays within it plus 1)
    // and the length of the stretch of input compared (`comparedSamples`, at
    // least 1), and clears the content.
    void prepare(float maximumGrainSamples, float maximumRatio, std::size_t maximumExtraSamples,
                 std::size_t comparedSamples);

    // Clears the content and restarts the grains without allocating.
    void reset() noexcept;

    // One input sample in, one shifted sample out. `ratio` lies in [1, the
    // maximum given to prepare()]: shifting down is not needed (SPEC 1.3
    // intervals). `grainSamples` lies in [minimumGrainSamples, the maximum
    // given to prepare()]. A ratio change moves the read position at once, so
    // it is not click-free: the caller crossfades interval changes (B7, slice
    // 4).
    [[nodiscard]] float process(float input, float ratio, float grainSamples) noexcept;

private:
    static constexpr std::size_t tapCount = 2;

    // The search for one tap's next restart. Lags are in samples: how much
    // older the second copy is than the first. The input compared is fixed
    // when the search starts; `elapsed` counts the samples since then, so a
    // delay measured at the start is `elapsed` samples longer now.
    struct Search
    {
        bool active = false;
        std::size_t elapsed = 0;
        std::size_t firstLag = 0;
        std::size_t lastLag = 0;
        std::size_t nextLag = 0;
        std::size_t lagsPerSample = 1;
        // The lag the extra delay is measured from: the distance the taps
        // would have with no extra delay. It may be fractional or negative.
        // Set when the search starts: if the ratio or the grain changes while
        // it runs, the restart uses the old distance. That one crossfade may
        // be out of phase, but the extra delay stays within its bounds, and
        // the next search uses the new values.
        float baseLag = 0.0f;
        double referenceEnergy = 0.0;
        double candidateEnergy = 0.0;
        double bestScore = 0.0;
        std::size_t bestLag = 0;
    };

    void startSearch(Search& search, float ratio, float grainSamples,
                     float restartedTapExtraDelay) const noexcept;
    void advanceSearch(Search& search) const noexcept;
    [[nodiscard]] float extraDelayFrom(const Search& search) const noexcept;

    // The sample that was `delay` samples old when the search started.
    [[nodiscard]] float atSearchStart(const Search& search, std::size_t delay) const noexcept;

    DelayLine delayLine;
    std::size_t searchSamples = 0;
    std::size_t correlationSamples = 1;

    // Position of the first tap within its grain, in [0, 1). The second tap
    // is half a grain further on.
    float phase = 0.0f;

    std::array<float, tapCount> extraDelay{};
    std::array<Search, tapCount> searches{};
};

} // namespace costalejana::dsp
