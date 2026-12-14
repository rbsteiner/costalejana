#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <vector>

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

// RMS of consecutive, non-overlapping windows of one channel. A trailing
// partial window is dropped: too short to compare with the others. A window
// containing NaN or Inf gives +infinity, so it fails any upper bound however
// the check is written (a NaN would pass `!(rms > limit)`). Throws
// std::invalid_argument for a window shorter than one sample.
[[nodiscard]] std::vector<float> windowedRms(const juce::AudioBuffer<float>& buffer, int channel,
                                             double windowSeconds, double sampleRate);

// Mean of one channel (DC offset, S6). NaN or Inf gives +infinity, as above.
[[nodiscard]] float mean(const juce::AudioBuffer<float>& buffer, int channel);

// Click detector settings (SPEC 4.3). The defaults are the indicative values
// of the SPEC.
struct ClickDetectorSettings
{
    double windowSeconds = 0.001;
    double contextSeconds = 0.050;
    float thresholdDb = 12.0f;
    float floorDb = -120.0f;
};

// Start sample of every window of one channel that holds a click (SPEC 4.3).
// The third difference of the signal is a cheap high-pass: it keeps sudden
// jumps and strongly attenuates low, steady content. Its RMS is measured in
// short windows, and a window is a click when it rises more than the
// threshold above the median of the windows around it.
[[nodiscard]] std::vector<int> findClicks(const juce::AudioBuffer<float>& buffer, int channel,
                                          double sampleRate,
                                          const ClickDetectorSettings& settings = {});

} // namespace costalejana::render
