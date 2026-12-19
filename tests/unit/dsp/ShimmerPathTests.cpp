#include "dsp/ShimmerPath.h"
#include "render/Metrics.h"
#include "render/Signals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <cstddef>

// Shimmer path unit tests (SPEC 1.3). B5 on the whole processor comes with
// the slice 4 criteria.

namespace
{

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;
using Catch::Matchers::WithinULP;
using costalejana::dsp::ShimmerPath;

constexpr double sampleRate = 48000.0;

// The first 0.2 s is left out of every measurement: the shifters read silence
// until their delay lines hold a full grain span.
constexpr int settlingSamples = 9600;

// 80 ms grain, 15 ms search and 10 ms compared at 48 kHz, the indicative
// values (SPEC 1.3, 2.4).
[[nodiscard]] ShimmerPath preparedPath()
{
    ShimmerPath path;
    path.prepare(3840.0f, 720, 480);
    return path;
}

[[nodiscard]] juce::AudioBuffer<float> processed(ShimmerPath& path,
                                                 const juce::AudioBuffer<float>& input,
                                                 float amount, const ShimmerPath::VoiceGains& gains)
{
    juce::AudioBuffer<float> output(1, input.getNumSamples());
    for (int sample = 0; sample < input.getNumSamples(); ++sample)
    {
        output.setSample(0, sample, path.process(input.getSample(0, sample), amount, gains));
    }
    return output;
}

[[nodiscard]] juce::AudioBuffer<float> settled(const juce::AudioBuffer<float>& signal)
{
    juce::AudioBuffer<float> tail(1, signal.getNumSamples() - settlingSamples);
    tail.copyFrom(0, 0, signal, 0, settlingSamples, tail.getNumSamples());
    return tail;
}

// RMS level of the settled output relative to the settled input, in dB, for a
// sine sent through the shifted voices only.
[[nodiscard]] double shiftedLevelDb(double sineHz, const ShimmerPath::VoiceGains& gains)
{
    auto path = preparedPath();
    const auto input = costalejana::render::sine(sampleRate, 1.2, sineHz);
    const auto output = settled(processed(path, input, 1.0f, gains));
    const auto reference = settled(input);
    const auto inputRms = reference.getRMSLevel(0, 0, reference.getNumSamples());
    const auto outputRms = output.getRMSLevel(0, 0, output.getNumSamples());
    return 20.0 * std::log10(static_cast<double>(outputRms / inputRms));
}

} // namespace

TEST_CASE("Shimmer path: amount 0 returns the input unchanged", "[unit][dsp]")
{
    auto path = preparedPath();
    const auto input = costalejana::render::whiteNoise(sampleRate, 0.5, 11);

    const auto output = processed(path, input, 0.0f, ShimmerPath::octaveAndFifthGains);

    CHECK_THAT(costalejana::render::maxAbsoluteDifference(output, input), WithinULP(0.0f, 0));
}

TEST_CASE("Shimmer path: each interval mode gives its own pitches", "[unit][dsp]")
{
    const auto input = costalejana::render::sine(sampleRate, 1.2, 220.0);
    const auto peakHz = [&input](const ShimmerPath::VoiceGains& gains, double fromHz, double toHz)
    {
        auto path = preparedPath();
        return costalejana::render::peakFrequencyHz(settled(processed(path, input, 1.0f, gains)), 0,
                                                    sampleRate, fromHz, toHz);
    };

    // The main peak of the whole range: the other voice must not show.
    CHECK_THAT(peakHz(ShimmerPath::octaveGains, 100.0, 2000.0), WithinRel(440.0, 0.01));
    CHECK_THAT(peakHz(ShimmerPath::fifthGains, 100.0, 2000.0), WithinRel(329.6, 0.01));
    // Both: one peak on each side of 380 Hz.
    CHECK_THAT(peakHz(ShimmerPath::octaveAndFifthGains, 380.0, 2000.0), WithinRel(440.0, 0.01));
    CHECK_THAT(peakHz(ShimmerPath::octaveAndFifthGains, 100.0, 380.0), WithinRel(329.6, 0.01));
}

TEST_CASE("Shimmer path: every interval mode keeps the level of a steady tone", "[unit][dsp]")
{
    // Equal power: the two voices of Octave + Fifth together are as loud as
    // either of them alone.
    CHECK_THAT(shiftedLevelDb(220.0, ShimmerPath::octaveGains), WithinAbs(0.0, 0.5));
    CHECK_THAT(shiftedLevelDb(220.0, ShimmerPath::fifthGains), WithinAbs(0.0, 0.5));
    CHECK_THAT(shiftedLevelDb(220.0, ShimmerPath::octaveAndFifthGains), WithinAbs(0.0, 0.5));
}

TEST_CASE("Shimmer path: content that would fold back is reduced before shifting", "[unit][dsp]")
{
    // A 15 kHz sine an octave up would be 30 kHz: at 48 kHz it folds to 18
    // kHz. An 18 kHz sine a fifth up folds to about 21 kHz. The two low-passes
    // take off 15.6 and 16.7 dB there; a single one only half of that.
    CHECK(shiftedLevelDb(15000.0, ShimmerPath::octaveGains) < -15.0);
    CHECK(shiftedLevelDb(18000.0, ShimmerPath::fifthGains) < -15.0);
}

TEST_CASE("Shimmer path: each voice has its own low-pass cutoff", "[unit][dsp]")
{
    // At its cutoff (9 kHz for the octave, 12 kHz for the fifth) a voice loses
    // 6 dB to its two low-passes, and 1 to 2 dB more to the grain crossfade
    // and the interpolated reads. A cutoff set too low would dull the shimmer.
    const auto octaveLevel = shiftedLevelDb(9000.0, ShimmerPath::octaveGains);
    const auto fifthLevel = shiftedLevelDb(12000.0, ShimmerPath::fifthGains);
    CHECK(octaveLevel < -6.0);
    CHECK(octaveLevel > -8.5);
    CHECK(fifthLevel < -6.0);
    CHECK(fifthLevel > -8.5);
}

TEST_CASE("Shimmer path: amount is a linear crossfade between the line and the voices",
          "[unit][dsp]")
{
    const auto input = costalejana::render::whiteNoise(sampleRate, 0.5, 11);
    auto shiftedOnly = preparedPath();
    auto mixed = preparedPath();
    constexpr float amount = 0.3f;
    const auto voices = processed(shiftedOnly, input, 1.0f, ShimmerPath::octaveGains);

    auto expected = input;
    expected.applyGain(1.0f - amount);
    expected.addFrom(0, 0, voices, 0, 0, voices.getNumSamples(), amount);

    const auto output = processed(mixed, input, amount, ShimmerPath::octaveGains);
    CHECK(costalejana::render::maxAbsoluteDifference(output, expected) <= 1e-6f);
}

TEST_CASE("Shimmer path: reset brings back the state after prepare", "[unit][dsp]")
{
    const auto input = costalejana::render::whiteNoise(sampleRate, 0.3, 11);
    auto path = preparedPath();
    const auto first = processed(path, input, 1.0f, ShimmerPath::octaveAndFifthGains);
    path.reset();
    const auto second = processed(path, input, 1.0f, ShimmerPath::octaveAndFifthGains);

    CHECK_THAT(costalejana::render::maxAbsoluteDifference(first, second), WithinULP(0.0f, 0));
}
