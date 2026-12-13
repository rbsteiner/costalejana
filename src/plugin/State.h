#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace costalejana::state
{

// Saved state is a few hundred bytes; anything far larger is not ours and is
// rejected before parsing.
inline constexpr int maxSizeInBytes = 64 * 1024;

// Restores parameter values from data written by getStateInformation. The data
// is untrusted (it comes from a host session or a preset file and may be
// corrupted or crafted), so every step is validated:
// - Unreadable structure (no data, too large, not XML, wrong root tag): every
//   parameter goes back to its default.
// - Invalid value for one parameter (missing, not a number, not finite, out of
//   range, or off the step of a choice or switch): only that parameter goes
//   back to its default; out-of-range values are not clamped, so corruption is
//   not hidden.
// - Unknown parameters, attributes and nodes are ignored.
void restore(juce::AudioProcessor& processor, const juce::Identifier& stateType, const void* data,
             int sizeInBytes);

} // namespace costalejana::state
