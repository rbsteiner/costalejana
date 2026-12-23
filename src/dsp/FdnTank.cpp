#include "FdnTank.h"

#include "Hadamard.h"
#include "LoopGain.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace costalejana::dsp
{

namespace
{

// 1 / sqrt(8): keeps the input and output vectors at unit length, so the
// energy injected equals the energy of the input.
constexpr float unitScale = 1.0f / (2.0f * std::numbers::sqrt2_v<float>);

// Signs of the output taps: rows 1 and 2 of the Hadamard matrix. They are
// orthogonal to each other and to the input vector (row 0, all +1), so the
// two outputs pick up different, uncorrelated mixes of the tail (B9).
constexpr std::array<float, FdnTank::lineCount> leftSigns{1, -1, 1, -1, 1, -1, 1, -1};
constexpr std::array<float, FdnTank::lineCount> rightSigns{1, 1, -1, -1, 1, 1, -1, -1};

// Any distinct non-zero values: they only need to differ, so that the four
// modulated lines wander independently.
constexpr std::array<std::uint32_t, FdnTank::lineCount / 2> modulationSeeds{
    0x9E3779B9U,
    0x7F4A7C15U,
    0xBB67AE85U,
    0x3C6EF372U,
};

} // namespace

void FdnTank::prepare(const std::array<float, lineCount>& fullSizeLengthsSamples,
                      double newSampleRate, float maximumModulationSamples, float modulationRateHz)
{
    assert(newSampleRate > 0.0 && maximumModulationSamples >= 0.0f);
    for (std::size_t line = 0; line < lineCount; ++line)
    {
        const auto length = fullSizeLengthsSamples[line];
        assert((length * minimumSize) - maximumModulationSamples >= 1.0f);
        // One sample beyond the longest delay: an interpolated read needs
        // the sample after the whole part.
        const auto longest = length + maximumModulationSamples;
        lines[line].prepare(static_cast<std::size_t>(std::ceil(longest)) + 1);
    }
    for (std::size_t index = 0; index < modulators.size(); ++index)
    {
        modulators[index].prepare(newSampleRate, modulationRateHz, modulationSeeds[index]);
    }
    fullSizeLengths = fullSizeLengthsSamples;
    sampleRate = static_cast<float>(newSampleRate);
    maximumModulation = maximumModulationSamples;
}

void FdnTank::reset() noexcept
{
    for (auto& line : lines)
    {
        line.reset();
    }
    for (auto& modulator : modulators)
    {
        modulator.reset();
    }
}

bool FdnTank::isPrepared() const noexcept
{
    return sampleRate > 0.0f;
}

FdnTank::Reading FdnTank::read(float size, float rt60Seconds, float modulationDepthSamples,
                               float hold) noexcept
{
    assert(size >= minimumSize && size <= 1.0f && rt60Seconds > 0.0f);
    assert(modulationDepthSamples >= 0.0f && modulationDepthSamples <= maximumModulation);
    assert(hold >= 0.0f && hold <= 1.0f);

    // Weighted as (1 - hold) and hold, so that a hold of exactly 1 gives
    // exactly the whole length and a gain of exactly 1 in float.
    const auto release = 1.0f - hold;
    Reading reading;
    for (std::size_t line = 0; line < lineCount; ++line)
    {
        const auto baseLength = fullSizeLengths[line] * size;
        auto freeLength = baseLength;
        if (line % 2 == 1)
        {
            freeLength += modulationDepthSamples * modulators[line / 2].next();
        }
        const auto length = (release * freeLength) + (hold * std::round(baseLength));
        const auto delayed = lines[line].readInterpolated(length);
        reading.output.left += leftSigns[line] * delayed;
        reading.output.right += rightSigns[line] * delayed;
        // From the real, modulated length, so the RT60 stays exact.
        // Recomputed every sample because the length moves (PROCESS.md,
        // slice 2 pending: revisit with P1).
        const auto gain = (release * loopGainForDecay(length / sampleRate, rt60Seconds)) + hold;
        reading.feedback[line] = gain * delayed;
    }

    reading.output.left *= unitScale;
    reading.output.right *= unitScale;
    return reading;
}

void FdnTank::write(float input, std::array<float, lineCount> feedback) noexcept
{
    const auto safeInput = std::isfinite(input) ? input : 0.0f;
    hadamard8(feedback);
    for (std::size_t line = 0; line < lineCount; ++line)
    {
        lines[line].write((unitScale * safeInput) + feedback[line]);
    }
}

} // namespace costalejana::dsp
