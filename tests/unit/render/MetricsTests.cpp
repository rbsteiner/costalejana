#include "render/Metrics.h"
#include "render/Signals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <limits>
#include <stdexcept>

// Render metrics (SPEC 4.3), tested on signals with known answers before the
// render tests rely on them.

namespace
{

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;
using costalejana::render::correlation;
using costalejana::render::mean;
using costalejana::render::peakFrequencyHz;
using costalejana::render::peakLevelDb;
using costalejana::render::rt60Seconds;
using costalejana::render::spectralCentroidHz;
using costalejana::render::windowedRms;

constexpr double sampleRate = 48000.0;

// 220 Hz completes exactly 22 cycles in 100 ms, so a 100 ms window of the sine
// holds whole cycles.
constexpr double sineHz = 220.0;
constexpr double windowSeconds = 0.1;

// One channel holding `value` in every sample.
[[nodiscard]] juce::AudioBuffer<float> constant(double seconds, float value)
{
    juce::AudioBuffer<float> buffer(1, static_cast<int>(std::lround(seconds * sampleRate)));
    buffer.clear();
    juce::FloatVectorOperations::fill(buffer.getWritePointer(0), value, buffer.getNumSamples());
    return buffer;
}

[[nodiscard]] int samplesIn(double seconds)
{
    return static_cast<int>(std::lround(seconds * sampleRate));
}

// White noise whose level falls by 60 dB every `rt60` seconds, starting
// after `silentSeconds` of silence: a reverb tail with a known answer.
[[nodiscard]] juce::AudioBuffer<float> decayingNoise(double rt60, double seconds,
                                                     double silentSeconds = 0.0)
{
    auto buffer = costalejana::render::whiteNoise(sampleRate, seconds, 7);
    const auto silent = samplesIn(silentSeconds);
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const auto time = static_cast<double>(sample - silent) / sampleRate;
        const auto gain = sample < silent ? 0.0 : std::pow(10.0, -3.0 * time / rt60);
        buffer.setSample(0, sample, buffer.getSample(0, sample) * static_cast<float>(gain));
    }
    return buffer;
}

// Two channels: `a` in the first, `b` in the second.
[[nodiscard]] juce::AudioBuffer<float> pair(const juce::AudioBuffer<float>& a,
                                            const juce::AudioBuffer<float>& b)
{
    juce::AudioBuffer<float> buffer(2, a.getNumSamples());
    buffer.copyFrom(0, 0, a, 0, 0, a.getNumSamples());
    buffer.copyFrom(1, 0, b, 0, 0, b.getNumSamples());
    return buffer;
}

// `a` plus `b` scaled by `gainB`, in one channel.
[[nodiscard]] juce::AudioBuffer<float> mixed(juce::AudioBuffer<float> a,
                                             const juce::AudioBuffer<float>& b, float gainB)
{
    a.addFrom(0, 0, b, 0, 0, a.getNumSamples(), gainB);
    return a;
}

} // namespace

TEST_CASE("Windowed RMS: a full-scale sine measures 1/sqrt(2) in every window", "[unit][render]")
{
    const auto rms = windowedRms(costalejana::render::sine(sampleRate, 1.0, sineHz), 0,
                                 windowSeconds, sampleRate);

    REQUIRE(rms.size() == 10);
    for (const auto value : rms)
    {
        CHECK_THAT(value, WithinRel(1.0f / std::sqrt(2.0f), 1e-5f));
    }
}

TEST_CASE("Windowed RMS: each window measures only its own samples", "[unit][render]")
{
    // Window k holds the value k, so a window that strays into its neighbour
    // measures something else.
    constexpr int numWindows = 4;
    const auto windowSamples = samplesIn(windowSeconds);
    juce::AudioBuffer<float> steps(1, numWindows * windowSamples);
    for (int sample = 0; sample < steps.getNumSamples(); ++sample)
    {
        const int window = sample / windowSamples;
        steps.setSample(0, sample, static_cast<float>(window));
    }

    const auto rms = windowedRms(steps, 0, windowSeconds, sampleRate);

    REQUIRE(rms.size() == numWindows);
    for (int window = 0; window < numWindows; ++window)
    {
        CHECK_THAT(rms[static_cast<std::size_t>(window)],
                   WithinAbs(static_cast<double>(window), 0.0));
    }
}

TEST_CASE("Windowed RMS: a trailing partial window is dropped", "[unit][render]")
{
    const auto rms = windowedRms(constant(1.05, 0.5f), 0, windowSeconds, sampleRate);

    CHECK(rms.size() == 10);
}

TEST_CASE("Windowed RMS: a window with NaN or Inf measures +infinity", "[unit][render]")
{
    const auto bad =
        GENERATE(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity());
    INFO("bad sample " << bad);

    auto buffer = constant(0.3, 0.5f);
    const auto badSample = samplesIn(windowSeconds) + 10; // inside window 1
    buffer.setSample(0, badSample, bad);

    const auto rms = windowedRms(buffer, 0, windowSeconds, sampleRate);

    REQUIRE(rms.size() == 3);
    CHECK_THAT(rms[0], WithinRel(0.5f, 1e-6f));
    CHECK(std::isinf(rms[1]));
    CHECK(rms[1] > 0.0f);
    CHECK_THAT(rms[2], WithinRel(0.5f, 1e-6f));
}

TEST_CASE("Windowed RMS: a window shorter than one sample is rejected", "[unit][render]")
{
    CHECK_THROWS_AS(windowedRms(constant(0.1, 0.5f), 0, 0.0, sampleRate), std::invalid_argument);
}

TEST_CASE("Mean: a constant measures its value", "[unit][render]")
{
    CHECK_THAT(mean(constant(1.0, 0.25f), 0), WithinRel(0.25f, 1e-6f));
}

TEST_CASE("Mean: a sine over whole cycles measures zero", "[unit][render]")
{
    CHECK_THAT(mean(costalejana::render::sine(sampleRate, 1.0, sineHz), 0), WithinAbs(0.0, 1e-6));
}

TEST_CASE("Mean: NaN or Inf measures +infinity", "[unit][render]")
{
    const auto bad =
        GENERATE(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity());
    INFO("bad sample " << bad);

    auto buffer = constant(0.1, 0.5f);
    buffer.setSample(0, 100, bad);

    const auto value = mean(buffer, 0);

    CHECK(std::isinf(value));
    CHECK(value > 0.0f);
}

TEST_CASE("RT60: a noise tail with a known decay measures that decay", "[unit][render]")
{
    const auto rt60 = GENERATE(0.5, 2.0, 6.0);
    INFO("RT60 " << rt60 << " s");

    // 1.5 x RT60 falls by 90 dB, well past the end of the fit at -35 dB.
    const auto tail = decayingNoise(rt60, 1.5 * rt60);

    CHECK_THAT(rt60Seconds(tail, 0, sampleRate), WithinRel(rt60, 0.02));
}

TEST_CASE("RT60: silence before the tail does not change the measurement", "[unit][render]")
{
    const auto tail = decayingNoise(1.0, 2.0, 0.3);

    CHECK_THAT(rt60Seconds(tail, 0, sampleRate), WithinRel(1.0, 0.02));
}

TEST_CASE("RT60: a silent channel is rejected", "[unit][render]")
{
    CHECK_THROWS_AS(rt60Seconds(constant(1.0, 0.0f), 0, sampleRate), std::invalid_argument);
}

TEST_CASE("RT60: a render that ends before one RT60 is rejected", "[unit][render]")
{
    // Cut at half its RT60, the tail has fallen only 30 dB.
    CHECK_THROWS_AS(rt60Seconds(decayingNoise(2.0, 1.0), 0, sampleRate), std::invalid_argument);
}

TEST_CASE("RT60: a channel with NaN or Inf is rejected", "[unit][render]")
{
    const auto bad =
        GENERATE(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity());
    INFO("bad sample " << bad);
    auto tail = decayingNoise(0.5, 1.0);
    tail.setSample(0, 100, bad);

    CHECK_THROWS_AS(rt60Seconds(tail, 0, sampleRate), std::invalid_argument);
}

TEST_CASE("Correlation: identical channels measure 1, inverted ones -1", "[unit][render]")
{
    const auto noise = costalejana::render::whiteNoise(sampleRate, 1.0, 3);
    auto inverted = noise;
    inverted.applyGain(-1.0f);

    CHECK_THAT(correlation(pair(noise, noise), 0, 1), WithinAbs(1.0, 1e-6));
    CHECK_THAT(correlation(pair(noise, inverted), 0, 1), WithinAbs(-1.0, 1e-6));
}

TEST_CASE("Correlation: unrelated noises measure near 0", "[unit][render]")
{
    const auto first = costalejana::render::whiteNoise(sampleRate, 1.0, 3);
    const auto second = costalejana::render::whiteNoise(sampleRate, 1.0, 4);

    // For 48000 independent samples the coefficient spreads by about
    // 1/sqrt(48000) = 0.005.
    CHECK_THAT(correlation(pair(first, second), 0, 1), WithinAbs(0.0, 0.02));
}

TEST_CASE("Correlation: a level difference or DC offset does not change it", "[unit][render]")
{
    const auto noise = costalejana::render::whiteNoise(sampleRate, 1.0, 3);
    auto scaledAndShifted = noise;
    scaledAndShifted.applyGain(0.25f);
    for (int sample = 0; sample < scaledAndShifted.getNumSamples(); ++sample)
    {
        scaledAndShifted.addSample(0, sample, 0.5f);
    }

    CHECK_THAT(correlation(pair(noise, scaledAndShifted), 0, 1), WithinAbs(1.0, 1e-5));
}

TEST_CASE("Correlation: NaN or Inf measures +infinity", "[unit][render]")
{
    const auto bad =
        GENERATE(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity());
    INFO("bad sample " << bad);
    const auto noise = costalejana::render::whiteNoise(sampleRate, 1.0, 3);
    auto broken = noise;
    broken.setSample(0, 100, bad);

    const auto value = correlation(pair(noise, broken), 0, 1);

    CHECK(std::isinf(value));
    CHECK(value > 0.0f);
}

TEST_CASE("Correlation: a constant channel is rejected", "[unit][render]")
{
    const auto noise = costalejana::render::whiteNoise(sampleRate, 1.0, 3);

    CHECK_THROWS_AS(correlation(pair(noise, constant(1.0, 0.5f)), 0, 1), std::invalid_argument);
}

TEST_CASE("Peak frequency: a sine is found within 0.1 %, on or between bins", "[unit][render]")
{
    // 1 s at 48 kHz, zero-padded to 65536 samples, puts the bins about
    // 0.73 Hz apart: these frequencies fall at various places between bins.
    const auto frequencyHz = GENERATE(220.0, 329.63, 440.0, 1000.7, 3333.3);

    const auto peak = peakFrequencyHz(costalejana::render::sine(sampleRate, 1.0, frequencyHz), 0,
                                      sampleRate, 50.0, 5000.0);

    CHECK_THAT(peak, WithinRel(frequencyHz, 0.001));
}

TEST_CASE("Peak frequency: the louder of two sines wins", "[unit][render]")
{
    const auto fifth = costalejana::render::sine(sampleRate, 1.0, 329.63);
    const auto octave = costalejana::render::sine(sampleRate, 1.0, 440.0);

    CHECK_THAT(peakFrequencyHz(mixed(fifth, octave, 0.5f), 0, sampleRate, 50.0, 5000.0),
               WithinRel(329.63, 0.001));
    CHECK_THAT(peakFrequencyHz(mixed(octave, fifth, 0.5f), 0, sampleRate, 50.0, 5000.0),
               WithinRel(440.0, 0.001));
}

TEST_CASE("Peak frequency: only the range is searched, even next to a much louder sine",
          "[unit][render]")
{
    // The quieter sine is 60 dB down. Without the window, the louder sine
    // 70 Hz away would leak about -47 dB into the range and win at its edge.
    const auto louder = costalejana::render::sine(sampleRate, 1.0, 329.63);
    const auto quieter = costalejana::render::sine(sampleRate, 1.0, 440.0);

    CHECK_THAT(peakFrequencyHz(mixed(louder, quieter, 0.001f), 0, sampleRate, 400.0, 500.0),
               WithinRel(440.0, 0.001));
}

TEST_CASE("Peak frequency: a silent or non-finite channel is rejected", "[unit][render]")
{
    auto signal = costalejana::render::sine(sampleRate, 1.0, 440.0);
    signal.setSample(0, 100, std::numeric_limits<float>::quiet_NaN());

    CHECK_THROWS_AS(peakFrequencyHz(constant(1.0, 0.0f), 0, sampleRate, 50.0, 5000.0),
                    std::invalid_argument);
    CHECK_THROWS_AS(peakFrequencyHz(signal, 0, sampleRate, 50.0, 5000.0), std::invalid_argument);
}

TEST_CASE("Peak frequency and level: a channel of fewer than 2 samples is rejected",
          "[unit][render]")
{
    // One sample holds no spectrum, and the Hann window over it would divide
    // by zero and return NaN instead of failing.
    juce::AudioBuffer<float> single(1, 1);
    single.setSample(0, 0, 0.5f);
    CHECK_THROWS_AS(peakFrequencyHz(single, 0, sampleRate, 50.0, 5000.0), std::invalid_argument);
    CHECK_THROWS_AS(peakLevelDb(single, 0, sampleRate, 50.0, 5000.0), std::invalid_argument);
}

TEST_CASE("Peak frequency: a range outside (0, Nyquist) is rejected", "[unit][render]")
{
    const auto signal = costalejana::render::sine(sampleRate, 1.0, 440.0);

    CHECK_THROWS_AS(peakFrequencyHz(signal, 0, sampleRate, 0.0, 5000.0), std::invalid_argument);
    CHECK_THROWS_AS(peakFrequencyHz(signal, 0, sampleRate, 50.0, 24000.0), std::invalid_argument);
}

TEST_CASE("Peak frequency: a NaN, infinite or huge minimum is rejected", "[unit][render]")
{
    const auto signal = costalejana::render::sine(sampleRate, 1.0, 440.0);
    const auto minHz = GENERATE(std::numeric_limits<double>::quiet_NaN(),
                                std::numeric_limits<double>::infinity(), 1e300);

    CHECK_THROWS_AS(peakFrequencyHz(signal, 0, sampleRate, minHz, 5000.0), std::invalid_argument);
}

TEST_CASE("Peak frequency: a NaN, infinite or huge maximum is rejected", "[unit][render]")
{
    const auto signal = costalejana::render::sine(sampleRate, 1.0, 440.0);
    const auto maxHz =
        GENERATE(std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
                 -std::numeric_limits<double>::infinity(), 1e300, -1e300);

    CHECK_THROWS_AS(peakFrequencyHz(signal, 0, sampleRate, 50.0, maxHz), std::invalid_argument);
}

TEST_CASE("Peak frequency: a range without a bin is rejected", "[unit][render]")
{
    const auto signal = costalejana::render::sine(sampleRate, 1.0, 440.0);

    CHECK_THROWS_AS(peakFrequencyHz(signal, 0, sampleRate, 440.30, 440.31), std::invalid_argument);
}

TEST_CASE("Peak level: a sine reads its own level, on or between bins", "[unit][render]")
{
    const auto frequencyHz = GENERATE(220.0, 329.63, 440.0, 1000.7, 3333.3);
    const auto gain = GENERATE(1.0f, 0.1f, 0.001f);
    INFO(frequencyHz << " Hz at gain " << gain);
    auto signal = costalejana::render::sine(sampleRate, 1.0, frequencyHz);
    signal.applyGain(gain);

    CHECK_THAT(peakLevelDb(signal, 0, sampleRate, 50.0, 5000.0),
               WithinAbs(20.0 * std::log10(static_cast<double>(gain)), 0.1));
}

TEST_CASE("Peak level: only the range is measured, even next to a much louder sine",
          "[unit][render]")
{
    const auto louder = costalejana::render::sine(sampleRate, 1.0, 329.63);
    const auto quieter = costalejana::render::sine(sampleRate, 1.0, 440.0);

    CHECK_THAT(peakLevelDb(mixed(louder, quieter, 0.001f), 0, sampleRate, 400.0, 500.0),
               WithinAbs(-60.0, 0.1));
}

TEST_CASE("Peak level: a silent channel is rejected", "[unit][render]")
{
    CHECK_THROWS_AS(peakLevelDb(constant(1.0, 0.0f), 0, sampleRate, 50.0, 5000.0),
                    std::invalid_argument);
}

TEST_CASE("Spectral centroid: a sine gives its own frequency, within 0.5 %", "[unit][render]")
{
    const auto frequencyHz = GENERATE(220.0, 1000.7, 3333.3);

    CHECK_THAT(
        spectralCentroidHz(costalejana::render::sine(sampleRate, 1.0, frequencyHz), 0, sampleRate),
        WithinRel(frequencyHz, 0.005));
}

TEST_CASE("Spectral centroid: two sines at the same level give their midpoint", "[unit][render]")
{
    const auto low = costalejana::render::sine(sampleRate, 1.0, 500.0);
    const auto high = costalejana::render::sine(sampleRate, 1.0, 2000.0);

    CHECK_THAT(spectralCentroidHz(mixed(low, high, 1.0f), 0, sampleRate), WithinRel(1250.0, 0.005));
}

TEST_CASE("Spectral centroid: a louder high sine pulls it up", "[unit][render]")
{
    // Power-weighted: amplitudes 1 and 0.5 weigh 4 to 1.
    const auto low = costalejana::render::sine(sampleRate, 1.0, 500.0);
    const auto high = costalejana::render::sine(sampleRate, 1.0, 2000.0);

    CHECK_THAT(spectralCentroidHz(mixed(high, low, 0.5f), 0, sampleRate),
               WithinRel(((4.0 * 2000.0) + 500.0) / 5.0, 0.005));
}

TEST_CASE("Spectral centroid: a silent or non-finite channel is rejected", "[unit][render]")
{
    auto signal = costalejana::render::sine(sampleRate, 1.0, 440.0);
    signal.setSample(0, 100, std::numeric_limits<float>::infinity());

    CHECK_THROWS_AS(spectralCentroidHz(constant(1.0, 0.0f), 0, sampleRate), std::invalid_argument);
    CHECK_THROWS_AS(spectralCentroidHz(signal, 0, sampleRate), std::invalid_argument);
}

TEST_CASE("Spectral centroid: a channel of fewer than 2 samples is rejected", "[unit][render]")
{
    juce::AudioBuffer<float> single(1, 1);
    single.setSample(0, 0, 0.5f);

    CHECK_THROWS_AS(spectralCentroidHz(single, 0, sampleRate), std::invalid_argument);
}
