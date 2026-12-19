#include "ShimmerPath.h"

#include <cassert>

namespace costalejana::dsp
{

namespace
{

constexpr float octaveRatio = 2.0f;
// Seven semitones up: 2^(7/12).
constexpr float fifthRatio = 1.498307077f;

// Where each low-pass cuts, as a share of the highest frequency its voice can
// shift without folding (SPEC 1.3, indicative): lower dulls the shimmer,
// higher lets more folded tones through.
constexpr float lowPassShare = 0.75f;

// The cutoff follows the sample rate, so the coefficient does not depend on
// it: frequencies here are fractions of the sample rate.
[[nodiscard]] float lowPassCoefficientFor(float ratio) noexcept
{
    const auto highestWithoutFolding = 0.5f / ratio;
    return OnePoleFilter::coefficientFor(lowPassShare * highestWithoutFolding, 1.0f);
}

} // namespace

void ShimmerPath::prepare(float newGrainSamples, std::size_t searchSamples,
                          std::size_t comparedSamples)
{
    grainSamples = newGrainSamples;
    octaveVoice.ratio = octaveRatio;
    fifthVoice.ratio = fifthRatio;
    for (auto* voice : {&octaveVoice, &fifthVoice})
    {
        voice->lowPassCoefficient = lowPassCoefficientFor(voice->ratio);
        voice->shifter.prepare(grainSamples, voice->ratio, searchSamples, comparedSamples);
    }
    reset();
}

void ShimmerPath::reset() noexcept
{
    for (auto* voice : {&octaveVoice, &fifthVoice})
    {
        for (auto& lowPass : voice->lowPasses)
        {
            lowPass.reset();
        }
        voice->shifter.reset();
    }
}

float ShimmerPath::process(float input, float amount, const VoiceGains& gains) noexcept
{
    assert(amount >= 0.0f && amount <= 1.0f);
    const auto shifted = (gains.octave * processVoice(octaveVoice, input)) +
                         (gains.fifth * processVoice(fifthVoice, input));
    return ((1.0f - amount) * input) + (amount * shifted);
}

float ShimmerPath::processVoice(Voice& voice, float input) const noexcept
{
    auto filtered = input;
    for (auto& lowPass : voice.lowPasses)
    {
        filtered = lowPass.lowPass(filtered, voice.lowPassCoefficient);
    }
    return voice.shifter.process(filtered, voice.ratio, grainSamples);
}

} // namespace costalejana::dsp
