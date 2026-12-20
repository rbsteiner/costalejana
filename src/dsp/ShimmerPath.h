#pragma once

#include "OnePoleFilter.h"
#include "PitchShifter.h"

#include <array>
#include <cstddef>
#include <numbers>

namespace costalejana::dsp
{

// The shimmer path (SPEC 1.3): two pitch-shifted copies of one tank line, an
// octave and a fifth up, mixed with the line itself. It sits inside the
// feedback loop, so each trip shifts what earlier trips already shifted: that
// is how the intervals stack up.
//
// Both voices always run and the interval mode only sets their gains. A voice
// that is switched in is then already full of signal, and no pitch ratio ever
// jumps.
//
// Each voice has a low-pass before its shifter. Reading the input `ratio`
// times faster is like dropping samples from it: whatever lies above half the
// sample rate divided by the ratio comes back as tones that belong to no
// interval (aliasing).
//
// prepare() allocates and must not run on the audio thread. Everything else
// is real-time safe.
class ShimmerPath
{
public:
    struct VoiceGains
    {
        float octave = 0.0f;
        float fifth = 0.0f;
    };

    // The interval modes (SPEC 1.3). With both voices on, each one is lowered
    // so that together they carry the power of one. That holds while the two
    // are unrelated: fully coherent voices would add up to a gain of 1.41
    // before the crossfade. No formula rules that out inside the loop; S3
    // checks that the tail does not grow.
    static constexpr VoiceGains octaveGains{.octave = 1.0f, .fifth = 0.0f};
    static constexpr VoiceGains fifthGains{.octave = 0.0f, .fifth = 1.0f};
    static constexpr VoiceGains octaveAndFifthGains{
        .octave = 1.0f / std::numbers::sqrt2_v<float>,
        .fifth = 1.0f / std::numbers::sqrt2_v<float>,
    };

    // Allocates and clears both voices. All in samples: the grain length (at
    // least PitchShifter::minimumGrainSamples), how far each grain restart
    // may move, and the length of the stretch it compares (PitchShifter.h).
    void prepare(float newGrainSamples, std::size_t searchSamples, std::size_t comparedSamples);

    // Clears the content without allocating.
    void reset() noexcept;

    // One sample of the line in, one out. `amount` lies in [0, 1]: 0 returns
    // the input, 1 only the shifted voices. The caller ramps `amount` and
    // `gains`: a jump in either is heard as a click.
    [[nodiscard]] float process(float input, float amount, const VoiceGains& gains) noexcept;

private:
    static constexpr std::size_t lowPassCount = 2;

    struct Voice
    {
        float ratio = 1.0f;
        float lowPassCoefficient = 0.0f;
        std::array<OnePoleFilter, lowPassCount> lowPasses;
        PitchShifter shifter;
    };

    [[nodiscard]] float processVoice(Voice& voice, float input) const noexcept;

    Voice octaveVoice;
    Voice fifthVoice;
    float grainSamples = 0.0f;
};

} // namespace costalejana::dsp
