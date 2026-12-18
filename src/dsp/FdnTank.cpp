#include "FdnTank.h"

#include "Hadamard.h"
#include "LoopGain.h"

#include <cassert>
#include <cmath>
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

} // namespace

void FdnTank::prepare(const std::array<float, lineCount>& fullSizeLengthsSamples,
                      double newSampleRate)
{
    assert(newSampleRate > 0.0);
    for (std::size_t line = 0; line < lineCount; ++line)
    {
        const auto length = fullSizeLengthsSamples[line];
        assert(length * minimumSize >= 1.0f);
        // One sample beyond the longest delay: an interpolated read needs
        // the sample after the whole part.
        lines[line].prepare(static_cast<std::size_t>(std::ceil(length)) + 1);
    }
    fullSizeLengths = fullSizeLengthsSamples;
    sampleRate = static_cast<float>(newSampleRate);
}

void FdnTank::reset() noexcept
{
    for (auto& line : lines)
    {
        line.reset();
    }
}

bool FdnTank::isPrepared() const noexcept
{
    return sampleRate > 0.0f;
}

FdnTank::StereoSample FdnTank::process(float input, float size, float rt60Seconds) noexcept
{
    assert(size >= minimumSize && size <= 1.0f && rt60Seconds > 0.0f);
    const auto safeInput = std::isfinite(input) ? input : 0.0f;

    StereoSample output;
    std::array<float, lineCount> feedback{};
    for (std::size_t line = 0; line < lineCount; ++line)
    {
        const auto length = fullSizeLengths[line] * size;
        const auto delayed = lines[line].readInterpolated(length);
        output.left += leftSigns[line] * delayed;
        output.right += rightSigns[line] * delayed;
        // Recomputed every sample because size glides (PROCESS.md, slice 2
        // pending: revisit with P1).
        feedback[line] = loopGainForDecay(length / sampleRate, rt60Seconds) * delayed;
    }

    hadamard8(feedback);
    for (std::size_t line = 0; line < lineCount; ++line)
    {
        lines[line].write((unitScale * safeInput) + feedback[line]);
    }

    output.left *= unitScale;
    output.right *= unitScale;
    return output;
}

} // namespace costalejana::dsp
