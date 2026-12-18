#pragma once

#include "Allpass.h"

#include <array>
#include <cstddef>

namespace costalejana::dsp
{

// Pre-diffusion (SPEC 1.3): allpass filters in series, smearing transients
// before they enter the tank so that percussive input does not come back as
// discrete echoes. All stages share one gain, the diffusion amount.
//
// prepare() allocates and must not run on the audio thread. Everything else
// is real-time safe.
class PreDiffuser
{
public:
    static constexpr std::size_t stageCount = 4;

    // Allocates each stage with its own delay (at least 1 sample each) and
    // clears the content. Delays with no common factor spread the echoes
    // instead of piling them up at the same times.
    void prepare(const std::array<std::size_t, stageCount>& delaySamples);

    // Clears the content without allocating.
    void reset() noexcept;

    // False until prepare() has run: processing before that is not allowed.
    [[nodiscard]] bool isPrepared() const noexcept;

    // One sample through every stage. The gain must lie in (-1, 1). A NaN or
    // infinite input is fed as 0: the stages hold feedback, where it would
    // recirculate for ever.
    [[nodiscard]] float process(float input, float gain) noexcept;

private:
    std::array<Allpass, stageCount> stages;
    bool prepared = false;
};

} // namespace costalejana::dsp
