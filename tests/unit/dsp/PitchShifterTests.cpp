#include "dsp/PitchShifter.h"
#include "render/Metrics.h"
#include "render/Signals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// Pitch shifter unit tests (SPEC 4.2), and B5 on the isolated shifter (SPEC
// 4.9, slice 3). The whole-processor B5 comes with slice 4.

namespace
{

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;
using costalejana::dsp::PitchShifter;

constexpr double sampleRate = 48000.0;

// 80 ms at 48 kHz, the indicative grain (SPEC 2.4).
constexpr float grainSamples = 3840.0f;

// The SPEC 1.3 intervals: an octave and a fifth up.
constexpr float octave = 2.0f;
const float fifth = std::pow(2.0f, 7.0f / 12.0f);

// 15 ms of search and 10 ms compared at 48 kHz, the indicative values (SPEC
// 1.3).
constexpr std::size_t searchSamples = 720;
constexpr std::size_t comparedSamples = 480;

[[nodiscard]] PitchShifter preparedShifter(float longestGrain = grainSamples)
{
    PitchShifter shifter;
    shifter.prepare(longestGrain, octave, searchSamples, comparedSamples);
    return shifter;
}

// Every sample of `input` through `shifter`.
[[nodiscard]] std::vector<float> shifted(PitchShifter& shifter, const std::vector<float>& input,
                                         float ratio, float grain = grainSamples)
{
    std::vector<float> output;
    output.reserve(input.size());
    for (const auto sample : input)
    {
        output.push_back(shifter.process(sample, ratio, grain));
    }
    return output;
}

// The first channel of a generated signal, as plain samples.
[[nodiscard]] std::vector<float> samplesOf(const juce::AudioBuffer<float>& buffer)
{
    std::vector<float> samples;
    samples.reserve(static_cast<std::size_t>(buffer.getNumSamples()));
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        samples.push_back(buffer.getSample(0, sample));
    }
    return samples;
}

[[nodiscard]] std::vector<float> noise(double seconds)
{
    return samplesOf(costalejana::render::whiteNoise(sampleRate, seconds, 11));
}

[[nodiscard]] float peakOf(const std::vector<float>& samples)
{
    float peak = 0.0f;
    for (const auto sample : samples)
    {
        peak = std::max(peak, std::abs(sample));
    }
    return peak;
}

// Main spectral peak, between 100 Hz and 2 kHz, of a 220 Hz sine shifted by
// `ratio` at `rate`, with the indicative times (80 ms grain, 15 ms search,
// 10 ms compared) converted to samples.
// The first 0.2 s is left out: the taps read silence until the delay line
// holds a full grain span.
[[nodiscard]] double shiftedSinePeakHz(float ratio, double rate)
{
    const auto grain = static_cast<float>(0.080 * rate);
    const auto toSamples = [rate](double seconds)
    { return static_cast<std::size_t>(std::lround(seconds * rate)); };
    PitchShifter shifter;
    shifter.prepare(grain, octave, toSamples(0.015), toSamples(0.010));
    const auto input = costalejana::render::sine(rate, 1.2, 220.0);
    const auto skipped = static_cast<int>(0.2 * rate);

    juce::AudioBuffer<float> output(1, input.getNumSamples() - skipped);
    for (int sample = 0; sample < input.getNumSamples(); ++sample)
    {
        const auto shiftedSample = shifter.process(input.getSample(0, sample), ratio, grain);
        if (sample >= skipped)
        {
            output.setSample(0, sample - skipped, shiftedSample);
        }
    }
    return costalejana::render::peakFrequencyHz(output, 0, rate, 100.0, 2000.0);
}

} // namespace

TEST_CASE("Pitch shifter: ratio 1 returns the input unchanged, with no latency", "[unit][dsp]")
{
    auto shifter = preparedShifter();
    const auto input = noise(0.5);

    // At ratio 1 both taps stay on the sample just written. Their weights sum
    // to 1, but in float `w x + (1 - w) x` can differ from x in the last
    // bit, so the comparison allows rounding.
    const auto output = shifted(shifter, input, 1.0f);
    float largestDifference = 0.0f;
    for (std::size_t sample = 0; sample < input.size(); ++sample)
    {
        largestDifference = std::max(largestDifference, std::abs(output[sample] - input[sample]));
    }
    CHECK_THAT(largestDifference, WithinAbs(0.0, 1e-6));
}

TEST_CASE("Pitch shifter: a constant input comes out constant once the delay line is full",
          "[unit][dsp]")
{
    // The two windows sum to 1 at every sample, so the grain jumps leave no
    // trace on a constant.
    const auto ratio = GENERATE(octave, fifth);
    auto shifter = preparedShifter();
    const std::vector<float> input(static_cast<std::size_t>(5.0f * grainSamples), 0.5f);

    const auto output = shifted(shifter, input, ratio);

    // The longest delay is (ratio - 1) x grain plus 2 samples; after that
    // every tap reads only the constant.
    const auto filled = static_cast<std::size_t>(std::ceil((ratio - 1.0f) * grainSamples)) + 2;
    for (auto sample = filled; sample < output.size(); ++sample)
    {
        CHECK_THAT(output[sample], WithinAbs(0.5, 1e-6));
    }
}

TEST_CASE("Pitch shifter: the output never exceeds the input peak", "[unit][dsp]")
{
    // Each tap is a weighted mean of two input samples and the windows sum
    // to 1, so the output is a weighted mean of input samples too. The
    // margin only covers float rounding.
    const auto ratio = GENERATE(octave, fifth);
    auto shifter = preparedShifter();
    const auto input = noise(2.0);

    CHECK(peakOf(shifted(shifter, input, ratio)) <= peakOf(input) + 1e-6f);
}

TEST_CASE("Pitch shifter: after reset() it behaves like a fresh shifter", "[unit][dsp]")
{
    auto fresh = preparedShifter();
    auto reused = preparedShifter();
    const auto input = noise(1.0);
    (void)shifted(reused, noise(0.3), fifth);

    reused.reset();

    CHECK(shifted(reused, input, fifth) == shifted(fresh, input, fifth));
}

TEST_CASE("Pitch shifter: silence in gives silence out", "[unit][dsp]")
{
    auto shifter = preparedShifter();
    const std::vector<float> silence(static_cast<std::size_t>(2.0f * grainSamples), 0.0f);

    CHECK_THAT(peakOf(shifted(shifter, silence, octave)), WithinAbs(0.0, 0.0));
}

TEST_CASE("Pitch shifter: the grain jumps leave no step in the output", "[unit][dsp]")
{
    // A full-scale 50 Hz sine read `ratio` times faster moves by at most
    // ratio x 2 pi x 50 / 48000 (about 0.013 at the octave) per sample, and
    // the windows add at most 2 x pi / grain (about 0.0016). A grain jump
    // heard without its window would step by up to 2.
    const auto ratio = GENERATE(octave, fifth);
    auto shifter = preparedShifter();
    const auto output =
        shifted(shifter, samplesOf(costalejana::render::sine(sampleRate, 1.0, 50.0)), ratio);

    float largestStep = 0.0f;
    for (std::size_t sample = 1; sample < output.size(); ++sample)
    {
        largestStep = std::max(largestStep, std::abs(output[sample] - output[sample - 1]));
    }
    CHECK(largestStep < 0.02f);
}

TEST_CASE("Pitch shifter: every grain, ratio and input keeps the reads inside the delay line",
          "[unit][dsp]")
{
    // The extra delay of every restart is asserted to stay within [0, search
    // + 1] and every read within the delay line; debug builds, which run the
    // tests, abort on a failed assert. Grains from the bottom to the top of
    // the int_grain_size range (30 to 150 ms), noise, a sine and silence.
    const auto grain = GENERATE(1440.0f, 3840.0f, 7200.0f);
    const auto ratio = GENERATE(octave, fifth);
    auto shifter = preparedShifter(7200.0f);
    auto input = noise(1.0);
    const auto tone = samplesOf(costalejana::render::sine(sampleRate, 1.0, 220.0));
    input.insert(input.end(), tone.begin(), tone.end());
    input.insert(input.end(), static_cast<std::size_t>(sampleRate), 0.0f);

    const auto output = shifted(shifter, input, ratio, grain);

    CHECK(peakOf(output) <= peakOf(input) + 1e-6f);
}

TEST_CASE("Pitch shifter: no read leaves the delay line while ratio and grain change",
          "[unit][dsp]")
{
    // Release builds compile the asserts out, so this test does not rely on
    // them. Two shifters differ only in the length of their delay line:
    // `exact` gets the size prepare() works out for these settings, `roomy`
    // about four times that. A read past the end of the exact line (or at
    // delay 0) wraps round to another sample, which in noise differs from the
    // one `roomy` finds, so the outputs must match bit for bit.
    // Not covered: an extra delay a few samples too long that still fits in
    // the line. Only the assert in extraDelayFrom() checks that exact bound.
    struct Setting
    {
        float ratio;
        float grain;
    };
    // The line must hold both the longest tap delay and the furthest read of a
    // search. The first is the longer one with a long grain, the second with
    // a short one, so both ends of the int_grain_size range are prepared.
    const auto longestGrain = GENERATE(1440.0f, 7200.0f);
    const auto settings = std::array{
        Setting{.ratio = octave, .grain = longestGrain}, Setting{.ratio = fifth, .grain = 1440.0f},
        Setting{.ratio = 1.0f, .grain = longestGrain},   Setting{.ratio = octave, .grain = 1440.0f},
        Setting{.ratio = fifth, .grain = longestGrain},
    };
    // Samples between changes: from less than half of the long grain, so that
    // changes fall inside its searches, up to several grains. None divides a
    // grain, so the changes fall at many different points of a search.
    const auto samplesPerSetting =
        GENERATE(std::size_t{997}, std::size_t{5003}, std::size_t{20011});
    auto exact = preparedShifter(longestGrain);
    auto roomy = preparedShifter(4.0f * longestGrain);
    const auto input = noise(2.5);

    std::size_t differences = 0;
    for (std::size_t sample = 0; sample < input.size(); ++sample)
    {
        const auto& setting = settings[(sample / samplesPerSetting) % settings.size()];
        const auto exactOutput = exact.process(input[sample], setting.ratio, setting.grain);
        const auto roomyOutput = roomy.process(input[sample], setting.ratio, setting.grain);
        if (std::bit_cast<std::uint32_t>(exactOutput) != std::bit_cast<std::uint32_t>(roomyOutput))
        {
            ++differences;
        }
    }
    CHECK(differences == 0);
}

TEST_CASE("B5 (component): a 220 Hz sine comes out an octave or a fifth up, within 1 %",
          "[unit][dsp]")
{
    CHECK_THAT(shiftedSinePeakHz(octave, sampleRate), WithinRel(440.0, 0.01));
    CHECK_THAT(shiftedSinePeakHz(fifth, sampleRate), WithinRel(329.6, 0.01));
}

TEST_CASE("B10 (pitch, component): B5 holds at 44.1, 48, 88.2 and 96 kHz", "[unit][dsp]")
{
    // No mutation proves this test, by decision (PROCESS.md, slice 3): the
    // shifter changes pitch through read speed, which does not depend on the
    // sample rate once the times are converted, so no reasonable mutation
    // breaks it here. The render-level B10 (pitch) in slice 4 must be proven
    // by mutation.
    const auto rate = GENERATE(44100.0, 48000.0, 88200.0, 96000.0);

    CHECK_THAT(shiftedSinePeakHz(octave, rate), WithinRel(440.0, 0.01));
    CHECK_THAT(shiftedSinePeakHz(fifth, rate), WithinRel(329.6, 0.01));
}
