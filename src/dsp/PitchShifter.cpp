#include "PitchShifter.h"

#include <cassert>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace costalejana::dsp
{

void PitchShifter::prepare(float maximumGrainSamples, float maximumRatio)
{
    assert(maximumGrainSamples >= 1.0f && maximumRatio >= 1.0f);
    // Delays run from 1 (the sample just written) to 1 + the longest span,
    // and an interpolated read needs one sample beyond its delay.
    const auto longestSpan = (maximumRatio - 1.0f) * maximumGrainSamples;
    delayLine.prepare(static_cast<std::size_t>(std::ceil(longestSpan)) + 2);
    phase = 0.0f;
}

void PitchShifter::reset() noexcept
{
    delayLine.reset();
    phase = 0.0f;
}

float PitchShifter::process(float input, float ratio, float grainSamples) noexcept
{
    assert(ratio >= 1.0f && grainSamples >= 1.0f);
    // Written first, so that delay 1 is this very input.
    delayLine.write(input);

    // Each tap's delay falls by `span` over a grain, that is by (ratio - 1)
    // samples per sample: it reads `ratio` samples for every one written.
    const auto span = (ratio - 1.0f) * grainSamples;
    const auto delayAt = [span](float tapPhase) { return 1.0f + (span * (1.0f - tapPhase)); };
    const auto secondPhase = phase < 0.5f ? phase + 0.5f : phase - 0.5f;
    const auto first = delayLine.readInterpolated(delayAt(phase));
    const auto second = delayLine.readInterpolated(delayAt(secondPhase));

    // Hann window sin^2(pi x phase). Half a grain later it is cos^2, so the
    // second tap's window is exactly 1 minus the first one's: the sum is 1
    // without rounding drift, and the output never exceeds the input peak.
    const auto sine = std::sin(std::numbers::pi_v<float> * phase);
    const auto firstWeight = sine * sine;
    const auto output = (firstWeight * first) + ((1.0f - firstWeight) * second);

    phase += 1.0f / grainSamples;
    if (phase >= 1.0f)
    {
        phase -= 1.0f;
    }
    return output;
}

} // namespace costalejana::dsp
