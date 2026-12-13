#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

// Measurements on rendered audio (SPEC 4.3). Only what the current slice's
// tests need; the rest of 4.3 is added with the slices that use it.
namespace costalejana::render
{

// True if any sample in any channel is NaN or infinite.
[[nodiscard]] bool containsNonFinite(const juce::AudioBuffer<float>& buffer);

// Largest absolute sample difference over all channels. The buffers must have
// the same shape. A NaN in either buffer gives infinity, so it is never
// mistaken for a match.
[[nodiscard]] float maxAbsoluteDifference(const juce::AudioBuffer<float>& a,
                                          const juce::AudioBuffer<float>& b);

// Same shape and the same bits in every sample (B8). Stricter than a zero
// difference: it also tells -0.0 from 0.0 and compares NaNs.
[[nodiscard]] bool bitIdentical(const juce::AudioBuffer<float>& a,
                                const juce::AudioBuffer<float>& b);

} // namespace costalejana::render
