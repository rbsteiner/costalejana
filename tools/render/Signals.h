#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

// Deterministic test signals generated in code (SPEC 4.3). All are mono, peak
// at 0 dBFS (except silence) and take their length in seconds, never samples.
namespace costalejana::render
{

[[nodiscard]] juce::AudioBuffer<float> silence(double sampleRate, double seconds);

// A single full-scale sample at the start, then silence.
[[nodiscard]] juce::AudioBuffer<float> impulse(double sampleRate, double seconds);

// Full-scale sine starting at phase 0.
[[nodiscard]] juce::AudioBuffer<float> sine(double sampleRate, double seconds, double frequencyHz);

// Uniform white noise in [-1, 1). The same seed always gives the same samples.
[[nodiscard]] juce::AudioBuffer<float> whiteNoise(double sampleRate, double seconds,
                                                  juce::int64 seed);

// `signal` with a raised-cosine fade-in over its first `fadeSeconds`: the gain
// rises smoothly from 0 to 1 and the rest is untouched. Starting a tone
// abruptly would itself be a click (B6), and its first half cycle would carry
// DC that a feedback loop amplifies (S6).
[[nodiscard]] juce::AudioBuffer<float> fadedIn(juce::AudioBuffer<float> signal, double sampleRate,
                                               double fadeSeconds);

} // namespace costalejana::render
