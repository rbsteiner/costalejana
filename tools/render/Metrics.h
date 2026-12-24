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

// Reverb decay time (RT60) of one channel, in seconds, by Schroeder backward
// integration (SPEC 4.3): the energy left after each sample (the sum of the
// squares from there to the end) is a smooth decay curve, even for noisy
// tails. A straight line is fitted to it in dB between -5 and -35 dB below
// its start, and extrapolated to -60 dB. The channel should hold the tail
// from its onset. The curve bends down near the end of a cut render, so the
// render must last at least one measured RT60 after the -5 dB point. Throws
// std::invalid_argument if the channel holds NaN or Inf, is silent, or ends
// too soon, so a broken render can never pass a bound.
[[nodiscard]] float rt60Seconds(const juce::AudioBuffer<float>& buffer, int channel,
                                double sampleRate);

// Pearson correlation coefficient between two channels (B9): 1 for identical
// signals, -1 for inverted ones, near 0 for unrelated ones. NaN or Inf in
// either channel gives +infinity, as above. Throws std::invalid_argument if a
// channel is constant: the coefficient is undefined there.
[[nodiscard]] float correlation(const juce::AudioBuffer<float>& buffer, int channelA, int channelB);

// Frequency of the strongest spectral component of one channel between
// `minHz` and `maxHz` (SPEC 4.3, spectral peaks; B5). The channel is weighted
// by a Hann window, which keeps a strong component from leaking far into the
// rest of the spectrum, zero-padded to a power of two and transformed by an
// FFT. The strongest bin inside the range is refined with a parabola through
// the dB magnitudes of it and its neighbours, which places the peak well
// inside one bin. Throws std::invalid_argument if the channel holds fewer
// than 2 samples, NaN or Inf, or is silent, or if the range is not inside
// (0, Nyquist) (a NaN limit never is) or holds no bin, so a broken render can
// never pass a bound.
[[nodiscard]] double peakFrequencyHz(const juce::AudioBuffer<float>& buffer, int channel,
                                     double sampleRate, double minHz, double maxHz);

// Level of that same component, in dB relative to a full-scale sine (0 dB for
// a sine that peaks at 1). Same measurement, same exceptions.
[[nodiscard]] double peakLevelDb(const juce::AudioBuffer<float>& buffer, int channel,
                                 double sampleRate, double minHz, double maxHz);

// Spectral centroid of one channel, in Hz (B3): the mean frequency of its
// spectrum, weighted by power, from 0 to Nyquist. The channel is weighted by
// a Hann window and zero-padded to a power of two, as above. Throws
// std::invalid_argument if the channel holds fewer than 2 samples, NaN or
// Inf, or is silent, so a broken render can never pass a bound.
[[nodiscard]] double spectralCentroidHz(const juce::AudioBuffer<float>& buffer, int channel,
                                        double sampleRate);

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
