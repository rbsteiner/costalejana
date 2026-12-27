#include "dsp/SoftLimiter.h"
#include "plugin/MacroCurves.h"
#include "render/Fixtures.h"
#include "render/Metrics.h"
#include "render/Renderer.h"
#include "render/Signals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <limits>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

// Render tests (SPEC 4.1): the whole processor, offline, measured. Renders run
// at 48 kHz (SPEC 3).

namespace
{

using Catch::Matchers::WithinRel;
using costalejana::render::BlockSizes;
using costalejana::render::ParameterChange;
using costalejana::render::ParameterValue;
using costalejana::render::RenderSettings;
using costalejana::render::renderThroughProcessor;

constexpr double sampleRate = 48000.0;
constexpr double renderSeconds = 2.0;
constexpr juce::int64 noiseSeed = 1234;

// B1 and B11 tolerances (SPEC 3.2).
constexpr float dryTolerance = 1e-6f;
constexpr float blockSizeTolerance = 1e-6f;

// Stereo input with the same signal in both channels: what Live always feeds.
[[nodiscard]] juce::AudioBuffer<float> toStereo(const juce::AudioBuffer<float>& mono)
{
    juce::AudioBuffer<float> stereo(2, mono.getNumSamples());
    stereo.copyFrom(0, 0, mono, 0, 0, mono.getNumSamples());
    stereo.copyFrom(1, 0, mono, 0, 0, mono.getNumSamples());
    return stereo;
}

// Values away from every default, so a render that ignored them would differ
// from one that applied them once parameters have an effect.
[[nodiscard]] std::vector<ParameterValue> nonDefaultParameters()
{
    return {
        {.id = "space", .value = 0.8f},    {.id = "shimmer", .value = 0.7f},
        {.id = "tone", .value = 0.2f},     {.id = "mix", .value = 1.0f},
        {.id = "interval", .value = 2.0f}, {.id = "freeze", .value = 0.0f},
    };
}

[[nodiscard]] std::string describe(const std::vector<ParameterValue>& parameters)
{
    juce::String text;
    for (const auto& [id, value] : parameters)
    {
        text << id << "=" << juce::String(value, 9) << " ";
    }
    return text.trimEnd().toStdString();
}

} // namespace

TEST_CASE("B8: two renders with the same input and settings are bit-identical", "[render]")
{
    const auto input =
        toStereo(costalejana::render::whiteNoise(sampleRate, renderSeconds, noiseSeed));
    const RenderSettings settings{
        .sampleRate = sampleRate,
        .blockSizes = BlockSizes::random(1024, 99),
        .parameters = nonDefaultParameters(),
        .changes = {},
    };
    INFO("input: white noise, seed " << noiseSeed << "; block sizes: random up to 1024, seed 99; "
                                     << describe(settings.parameters));

    const auto first = renderThroughProcessor(input, settings);
    const auto second = renderThroughProcessor(input, settings);

    CHECK(costalejana::render::bitIdentical(first, second));
}

TEST_CASE("B11: the output does not depend on the block size", "[render]")
{
    const auto input =
        toStereo(costalejana::render::whiteNoise(sampleRate, renderSeconds, noiseSeed));
    const auto parameters = nonDefaultParameters();
    const auto reference = renderThroughProcessor(input, {
                                                             .sampleRate = sampleRate,
                                                             .blockSizes = BlockSizes::fixed(1),
                                                             .parameters = parameters,
                                                             .changes = {},
                                                         });

    constexpr juce::int64 blockSeed = 7;
    const auto [description, blockSizes] =
        GENERATE_COPY(std::pair{std::string("fixed 32"), BlockSizes::fixed(32)},
                      std::pair{std::string("fixed 128"), BlockSizes::fixed(128)},
                      std::pair{std::string("fixed 1024"), BlockSizes::fixed(1024)},
                      std::pair{std::string("random up to 1024, seed ") + std::to_string(blockSeed),
                                BlockSizes::random(1024, blockSeed)});
    INFO("block sizes: " << description << " (reference: fixed 1); input: white noise, seed "
                         << noiseSeed << "; " << describe(parameters));

    const auto output = renderThroughProcessor(input, {
                                                          .sampleRate = sampleRate,
                                                          .blockSizes = blockSizes,
                                                          .parameters = parameters,
                                                          .changes = {},
                                                      });

    CHECK(costalejana::render::maxAbsoluteDifference(output, reference) < blockSizeTolerance);
}

TEST_CASE("B1: a render with variable block sizes passes the input through", "[render]")
{
    // B8, B11 and S1 would also pass on a processor that output silence; this
    // pins the dry path over many blocks, which the B1 unit tests check on one.
    const auto stereoInput = GENERATE(false, true);
    constexpr juce::int64 blockSeed = 11;
    INFO("input: " << (stereoInput ? "stereo, white noise seeds " : "mono, white noise seed ")
                   << noiseSeed << (stereoInput ? " and " + std::to_string(noiseSeed + 1) : "")
                   << "; block sizes: random up to 1024, seed " << blockSeed << "; mix=0");

    const auto left = costalejana::render::whiteNoise(sampleRate, renderSeconds, noiseSeed);
    const auto right = costalejana::render::whiteNoise(sampleRate, renderSeconds, noiseSeed + 1);

    // Mono input must reach both outputs. Stereo input gets different noise
    // per channel, so a swapped or duplicated channel fails.
    juce::AudioBuffer<float> input(left);
    auto expected = toStereo(left);
    if (stereoInput)
    {
        expected.copyFrom(1, 0, right, 0, 0, right.getNumSamples());
        input = expected;
    }

    const auto output =
        renderThroughProcessor(input, {
                                          .sampleRate = sampleRate,
                                          .blockSizes = BlockSizes::random(1024, blockSeed),
                                          .parameters = {{.id = "mix", .value = 0.0f}},
                                          .changes = {},
                                      });

    CHECK(costalejana::render::maxAbsoluteDifference(output, expected) <= dryTolerance);
}

TEST_CASE("S1: no NaN or Inf over a seeded sweep of the parameter space", "[render][slow]")
{
    constexpr juce::int64 sweepSeed = 20261213;
    constexpr int randomCombinations = 32;

    // Every random combination of the four knobs gets one (Interval, Freeze)
    // pair, rotating through all six, so each pair is covered explicitly at the
    // cost of one render per combination and signal.
    std::vector<std::vector<ParameterValue>> combinations;
    combinations.push_back({
        {.id = "space", .value = 0.0f},
        {.id = "shimmer", .value = 0.0f},
        {.id = "tone", .value = 0.0f},
        {.id = "mix", .value = 0.0f},
        {.id = "interval", .value = 0.0f},
        {.id = "freeze", .value = 0.0f},
    });
    combinations.push_back({
        {.id = "space", .value = 1.0f},
        {.id = "shimmer", .value = 1.0f},
        {.id = "tone", .value = 1.0f},
        {.id = "mix", .value = 1.0f},
        {.id = "interval", .value = 2.0f},
        {.id = "freeze", .value = 1.0f},
    });
    juce::Random random(sweepSeed);
    for (int i = 0; i < randomCombinations; ++i)
    {
        const auto pair = i % 6;
        combinations.push_back({
            {.id = "space", .value = random.nextFloat()},
            {.id = "shimmer", .value = random.nextFloat()},
            {.id = "tone", .value = random.nextFloat()},
            {.id = "mix", .value = random.nextFloat()},
            {.id = "interval", .value = static_cast<float>(pair % 3)},
            {.id = "freeze", .value = pair >= 3 ? 1.0f : 0.0f},
        });
    }

    const std::array signals{
        std::pair{std::string("silence"), costalejana::render::silence(sampleRate, renderSeconds)},
        std::pair{std::string("impulse"), costalejana::render::impulse(sampleRate, renderSeconds)},
        std::pair{std::string("white noise, seed ") + std::to_string(noiseSeed),
                  costalejana::render::whiteNoise(sampleRate, renderSeconds, noiseSeed)},
        std::pair{std::string("sine 220 Hz"),
                  costalejana::render::sine(sampleRate, renderSeconds, 220.0)},
    };

    size_t index = 0;
    for (const auto& parameters : combinations)
    {
        for (const auto& [signalName, signal] : signals)
        {
            INFO("sweep seed " << sweepSeed << ", combination " << index
                               << " (0 and 1 are the corners); " << describe(parameters)
                               << "; signal: " << signalName);
            const auto output =
                renderThroughProcessor(toStereo(signal), {
                                                             .sampleRate = sampleRate,
                                                             .blockSizes = BlockSizes::fixed(512),
                                                             .parameters = parameters,
                                                             .changes = {},
                                                         });
            CHECK_FALSE(costalejana::render::containsNonFinite(output));
        }
        ++index;
    }
}

TEST_CASE("B6: jumping a float parameter 0 to 1 and back between two blocks makes no click",
          "[render]")
{
    const auto* jumping = GENERATE("space", "shimmer", "tone", "mix");
    INFO("jumping " << jumping << "; 220 Hz sine at -20 dBFS faded in over 50 ms; blocks of 512");

    // At -20 dBFS (SPEC 3.2, B6): a sustained full-scale tone builds up in the
    // tank at the long RT60 of Space 1 until the wet limiter saturates, and
    // its harmonics look like clicks to the detector. B6 is about parameter
    // jumps, not the limiter.
    constexpr float level = 0.1f;
    auto input = costalejana::render::fadedIn(costalejana::render::sine(sampleRate, 3.0, 220.0),
                                              sampleRate, 0.05);
    input.applyGain(level);

    // Mix 1 unless Mix itself jumps: with no dry signal, nothing masks a
    // click in the wet path.
    std::vector<ParameterValue> parameters{{.id = jumping, .value = 0.0f}};
    if (juce::String(jumping) != "mix")
    {
        parameters.push_back({.id = "mix", .value = 1.0f});
    }
    const auto output =
        renderThroughProcessor(input, {
                                          .sampleRate = sampleRate,
                                          .blockSizes = BlockSizes::fixed(512),
                                          .parameters = parameters,
                                          .changes =
                                              {
                                                  {.atSeconds = 1.0, .id = jumping, .value = 1.0f},
                                                  {.atSeconds = 2.0, .id = jumping, .value = 0.0f},
                                              },
                                      });

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto clicks = costalejana::render::findClicks(output, channel, sampleRate);
        INFO("channel " << channel << ": " << clicks.size() << " clicks, first at sample "
                        << (clicks.empty() ? -1 : clicks.front()));
        CHECK(clicks.empty());
    }
}

TEST_CASE("S2: with Mix at 100 % the output peak never exceeds -0.1 dBFS", "[render]")
{
    const auto space = GENERATE(0.0f, 0.5f, 1.0f);
    const auto useNoise = GENERATE(true, false);
    INFO("space " << space << "; " << (useNoise ? "full-scale white noise" : "220 Hz sine")
                  << "; 3 s; blocks of 512");

    const auto input = useNoise ? costalejana::render::whiteNoise(sampleRate, 3.0, noiseSeed)
                                : costalejana::render::sine(sampleRate, 3.0, 220.0);
    const auto output = renderThroughProcessor(
        input, {
                   .sampleRate = sampleRate,
                   .blockSizes = BlockSizes::fixed(512),
                   .parameters = {{.id = "mix", .value = 1.0f}, {.id = "space", .value = space}},
                   .changes = {},
               });

    // -0.1 dBFS, written out here so the test does not borrow the value it
    // checks from the code under test.
    const auto ceiling = juce::Decibels::decibelsToGain(-0.1f);
    for (int channel = 0; channel < 2; ++channel)
    {
        INFO("channel " << channel);
        CHECK(output.getMagnitude(channel, 0, output.getNumSamples()) <= ceiling);
    }
}

TEST_CASE("S3: no runaway, the tail never rises 1 dB above its level 2 s after the input",
          "[render][slow]")
{
    constexpr double inputSeconds = 2.0;
    constexpr double silenceSeconds = 120.0;
    constexpr double windowSeconds = 0.4;
    const auto interval = GENERATE(0.0f, 1.0f, 2.0f);
    INFO("interval " << interval << " (0 Octave, 1 Fifth, 2 Octave + Fifth); Space 1, Shimmer 1, "
                     << "Freeze off, Mix 1; 2 s of white noise peaking at -50 dBFS, then 120 s of "
                     << "silence; RMS in 400 ms windows");

    auto input =
        costalejana::render::whiteNoise(sampleRate, inputSeconds + silenceSeconds, noiseSeed);
    const auto inputSamples = static_cast<int>(std::lround(inputSeconds * sampleRate));
    input.applyGain(0, inputSamples, juce::Decibels::decibelsToGain(-50.0f));
    input.clear(inputSamples, input.getNumSamples() - inputSamples);

    const auto output =
        renderThroughProcessor(input, {
                                          .sampleRate = sampleRate,
                                          .blockSizes = BlockSizes::fixed(512),
                                          .parameters =
                                              {
                                                  {.id = "space", .value = 1.0f},
                                                  {.id = "shimmer", .value = 1.0f},
                                                  {.id = "interval", .value = interval},
                                                  {.id = "freeze", .value = 0.0f},
                                                  {.id = "mix", .value = 1.0f},
                                              },
                                          .changes = {},
                                      });

    // The reference window starts 2 s after the input stopped.
    const auto referenceWindow =
        static_cast<std::size_t>(std::lround((inputSeconds + 2.0) / windowSeconds));
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto rms =
            costalejana::render::windowedRms(output, channel, windowSeconds, sampleRate);
        REQUIRE(rms.size() > referenceWindow);
        const auto reference = rms[referenceWindow];
        INFO("channel " << channel << ": reference "
                        << juce::Decibels::gainToDecibels(reference, -200.0f) << " dBFS RMS");

        // Validity guard: the limiter would flatten a runaway near its knee,
        // and a silent loop would pass trivially. Either makes the test
        // meaningless, so it fails as invalid rather than passing.
        const auto kneeMinus20Db = costalejana::dsp::softLimiter::knee * 0.1f;
        if (!(reference <= kneeMinus20Db) ||
            !(reference >= juce::Decibels::decibelsToGain(-100.0f, -200.0f)))
        {
            FAIL("invalid S3 setup: the reference level must sit between -100 dBFS and 20 dB "
                 "below the wet limiter knee");
        }

        const auto limit = reference * juce::Decibels::decibelsToGain(1.0f);
        for (auto window = referenceWindow; window < rms.size(); ++window)
        {
            INFO("window at " << static_cast<double>(window) * windowSeconds
                              << " s: " << juce::Decibels::gainToDecibels(rms[window], -200.0f)
                              << " dBFS RMS");
            REQUIRE(rms[window] <= limit);
        }
    }
}

TEST_CASE("S6: the output mean over 10 s stays below 1e-4", "[render][slow]")
{
    // At -20 dBFS (SPEC 3.2, S6): a sustained full-scale tone saturates the
    // wet limiter, which turns an asymmetric wave (a tone plus its octave)
    // into a constant.
    constexpr float level = 0.1f;
    constexpr double seconds = 10.0;
    const auto space = GENERATE(0.0f, 0.5f, 1.0f);
    const std::string signal = GENERATE("sine", "white noise", "constant", "silence");
    INFO("space " << space << "; " << signal << " peaking at -20 dBFS (the sine is 220 Hz, faded "
                  << "in over 50 ms; noise seed " << noiseSeed << "); Shimmer 1, Octave + Fifth, "
                  << "Mix 1; " << seconds << " s");

    auto input = costalejana::render::silence(sampleRate, seconds);
    if (signal == "sine")
    {
        // Faded in: an abrupt start carries DC of its own (PROCESS.md, slice 1
        // plan decisions).
        input = costalejana::render::fadedIn(costalejana::render::sine(sampleRate, seconds, 220.0),
                                             sampleRate, 0.05);
    }
    else if (signal == "white noise")
    {
        input = costalejana::render::whiteNoise(sampleRate, seconds, noiseSeed);
    }
    else if (signal == "constant")
    {
        juce::FloatVectorOperations::fill(input.getWritePointer(0), 1.0f, input.getNumSamples());
    }
    input.applyGain(level);
    const auto output =
        renderThroughProcessor(input, {
                                          .sampleRate = sampleRate,
                                          .blockSizes = BlockSizes::fixed(512),
                                          .parameters =
                                              {
                                                  {.id = "space", .value = space},
                                                  {.id = "shimmer", .value = 1.0f},
                                                  // Both voices: the most asymmetric wave.
                                                  {.id = "interval", .value = 2.0f},
                                                  {.id = "mix", .value = 1.0f},
                                              },
                                          .changes = {},
                                      });

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto mean = costalejana::render::mean(output, channel);
        INFO("channel " << channel << ": mean " << mean);
        CHECK(std::abs(mean) < 1e-4f);
    }
}

namespace
{

// S5 "silence": the tail of an impulse decaying into silence at Space 0
// (RT60 0.8 s). In 12 s it falls about 900 dB, through the whole subnormal
// range: without flush-to-zero it would still hold subnormals at the end.
constexpr double tailSeconds = 12.0;

[[nodiscard]] RenderSettings spaceZeroWetOnly()
{
    return {
        .sampleRate = sampleRate,
        .blockSizes = BlockSizes::fixed(512),
        .parameters = {{.id = "space", .value = 0.0f}, {.id = "mix", .value = 1.0f}},
        .changes = {},
    };
}

// CPU time of the calling thread, not wall time: the suite runs tests in
// parallel, and load from the others would otherwise count against S5 (slice
// 5 review). The render runs on this thread.
[[nodiscard]] double threadCpuSeconds()
{
    timespec now{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now) != 0)
    {
        throw std::runtime_error("clock_gettime failed");
    }
    return static_cast<double>(now.tv_sec) + (static_cast<double>(now.tv_nsec) / 1e9);
}

// Shortest of several timings of the same render, to keep scheduler noise
// out of the comparison.
[[nodiscard]] double fastestRenderSeconds(const juce::AudioBuffer<float>& input)
{
    constexpr int runs = 5;
    auto fastest = std::numeric_limits<double>::infinity();
    for (int run = 0; run < runs; ++run)
    {
        const auto start = threadCpuSeconds();
        std::ignore = renderThroughProcessor(input, spaceZeroWetOnly());
        fastest = std::min(fastest, threadCpuSeconds() - start);
    }
    return fastest;
}

} // namespace

TEST_CASE("S5: a tail decaying into silence holds no subnormal values", "[render]")
{
    const auto output = renderThroughProcessor(
        costalejana::render::impulse(sampleRate, tailSeconds), spaceZeroWetOnly());

    for (int channel = 0; channel < 2; ++channel)
    {
        INFO("channel " << channel);
        int subnormals = 0;
        for (int sample = 0; sample < output.getNumSamples(); ++sample)
        {
            if (std::fpclassify(output.getSample(channel, sample)) == FP_SUBNORMAL)
            {
                ++subnormals;
            }
        }
        CHECK(subnormals == 0);
        // The tail really reached silence, so the check above covered the
        // whole way down.
        CHECK(std::abs(output.getSample(channel, output.getNumSamples() - 1)) <= 0.0f);
    }
}

TEST_CASE("S5: processing silence costs at most 1.5 x processing a normal signal", "[render][slow]")
{
    // This is the SPEC criterion, but on its own it guards little: Apple
    // Silicon handles subnormals at full speed, so it passes even without
    // flush-to-zero (verified by mutation). The deterministic "no subnormal
    // values" test above is what catches a missing ScopedNoDenormals.
    const auto silenceSeconds =
        fastestRenderSeconds(costalejana::render::impulse(sampleRate, tailSeconds));
    const auto noiseSeconds =
        fastestRenderSeconds(costalejana::render::whiteNoise(sampleRate, tailSeconds, noiseSeed));
    INFO("decaying tail " << silenceSeconds << " s, white noise " << noiseSeconds
                          << " s of thread CPU time (fastest of 5 renders of 12 s)");

    CHECK(silenceSeconds <= 1.5 * noiseSeconds);
}

TEST_CASE("Automated Mix gives the same level at 32 and 512-sample blocks", "[render]")
{
    // Mix climbs from 0 to 1 over 1 s with a new value every 1 ms, finer than
    // either block size, so the target moves at every block, as host
    // automation does. Smoothing must follow it the same way whatever the
    // block size; the changes land up to one block apart, hence a tolerance.
    constexpr double stepSeconds = 0.001;
    constexpr int steps = 1000;
    constexpr float toleranceDb = 0.5f;
    std::vector<ParameterChange> automation;
    for (int step = 1; step <= steps; ++step)
    {
        automation.push_back({
            .atSeconds = 0.2 + (step * stepSeconds),
            .id = "mix",
            .value = static_cast<float>(step) / steps,
        });
    }

    const auto input = costalejana::render::fadedIn(
        costalejana::render::sine(sampleRate, 1.5, 220.0), sampleRate, 0.05);
    const auto renderWithBlocks = [&](int blockSize)
    {
        return renderThroughProcessor(input, {
                                                 .sampleRate = sampleRate,
                                                 .blockSizes = BlockSizes::fixed(blockSize),
                                                 .parameters = {{.id = "mix", .value = 0.0f}},
                                                 .changes = automation,
                                             });
    };
    const auto small = renderWithBlocks(32);
    const auto large = renderWithBlocks(512);

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto smallRms = costalejana::render::windowedRms(small, channel, 0.05, sampleRate);
        const auto largeRms = costalejana::render::windowedRms(large, channel, 0.05, sampleRate);
        REQUIRE(smallRms.size() == largeRms.size());
        for (std::size_t window = 0; window < smallRms.size(); ++window)
        {
            const auto differenceDb = std::abs(juce::Decibels::gainToDecibels(smallRms[window]) -
                                               juce::Decibels::gainToDecibels(largeRms[window]));
            INFO("channel " << channel << ", window at " << static_cast<double>(window) * 0.05
                            << " s: " << differenceDb << " dB apart");
            CHECK(differenceDb <= toleranceDb);
        }
    }
}

TEST_CASE("One NaN in the input does not poison the wet signal", "[render]")
{
    // The dry path is never processed (product principle 5), so the bad
    // sample itself still reaches the output: even at Mix 1 its dry gain of
    // 0 times NaN is NaN. What must not happen is the loop keeping it: every
    // sample after it must be finite.
    constexpr int badSample = 1000;
    auto input = costalejana::render::fadedIn(costalejana::render::sine(sampleRate, 1.0, 220.0),
                                              sampleRate, 0.05);
    input.setSample(0, badSample, std::numeric_limits<float>::quiet_NaN());

    auto output =
        renderThroughProcessor(input, {
                                          .sampleRate = sampleRate,
                                          .blockSizes = BlockSizes::fixed(512),
                                          .parameters =
                                              {
                                                  {.id = "mix", .value = 1.0f},
                                                  {.id = "space", .value = 1.0f},
                                                  // Both voices on, so the shifted path is covered.
                                                  {.id = "shimmer", .value = 1.0f},
                                                  {.id = "interval", .value = 2.0f},
                                              },
                                          .changes = {},
                                      });

    const juce::AudioBuffer<float> afterBadSample(
        output.getArrayOfWritePointers(), 2, badSample + 1, output.getNumSamples() - badSample - 1);
    CHECK_FALSE(costalejana::render::containsNonFinite(afterBadSample));
}

namespace
{

// An impulse at -20 dBFS into the wet path only, rendered for `seconds`.
// Low enough that the wet limiter never acts: B2 and B10 measure the loop,
// not the limiter (PROCESS.md, slice 2 plan decisions). The callers check it.
[[nodiscard]] juce::AudioBuffer<float> impulseTail(double rate, double seconds, float space)
{
    auto input = costalejana::render::impulse(rate, seconds);
    input.applyGain(juce::Decibels::decibelsToGain(-20.0f));
    return renderThroughProcessor(input, {
                                             .sampleRate = rate,
                                             .blockSizes = BlockSizes::fixed(512),
                                             .parameters =
                                                 {
                                                     {.id = "space", .value = space},
                                                     {.id = "shimmer", .value = 0.0f},
                                                     {.id = "mix", .value = 1.0f},
                                                 },
                                             .changes = {},
                                         });
}

// The limiter is linear below its knee, so a peak under it means the limiter
// left the tail untouched.
void requireLimiterIdle(const juce::AudioBuffer<float>& output)
{
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto peak = output.getMagnitude(channel, 0, output.getNumSamples());
        INFO("channel " << channel << ": peak " << juce::Decibels::gainToDecibels(peak) << " dBFS");
        if (!(peak < costalejana::dsp::softLimiter::knee))
        {
            FAIL("invalid setup: the wet limiter acted on the impulse tail");
        }
    }
}

} // namespace

TEST_CASE("B2: the measured RT60 is within 20 % of int_decay at the Space anchors", "[render]")
{
    const auto space = GENERATE(0.0f, 0.25f, 0.5f, 0.75f);
    // int_decay is the Space curve itself (SPEC 2.4): reading it from the
    // table keeps the test right when the curve is tuned.
    const auto expected =
        costalejana::macro::evaluate(costalejana::macro::spaceToDecaySeconds, space);
    // The RT60 metric needs one measured RT60 after its fit starts; 1.5 x the
    // expected value covers the +20 % bound with room to spare.
    const auto seconds = (1.5 * expected) + 1.0;
    INFO("space " << space << ", int_decay " << expected << " s; impulse at -20 dBFS, Shimmer 0, "
                  << "Mix 1, " << seconds << " s at 48 kHz");

    const auto output = impulseTail(sampleRate, seconds, space);
    requireLimiterIdle(output);

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto rt60 = costalejana::render::rt60Seconds(output, channel, sampleRate);
        INFO("channel " << channel << ": RT60 " << rt60 << " s");
        CHECK(rt60 >= 0.8f * expected);
        CHECK(rt60 <= 1.2f * expected);
    }
}

TEST_CASE("B2: at Space 1 the measured RT60 is at least 30 s", "[render][slow]")
{
    // int_decay is 60 s here; the render lasts long enough for the metric to
    // measure a tail that long, so the bound is checked, not assumed.
    constexpr double seconds = 91.0;
    INFO("space 1; impulse at -20 dBFS, Shimmer 0, Mix 1, " << seconds << " s at 48 kHz");

    const auto output = impulseTail(sampleRate, seconds, 1.0f);
    requireLimiterIdle(output);

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto rt60 = costalejana::render::rt60Seconds(output, channel, sampleRate);
        INFO("channel " << channel << ": RT60 " << rt60 << " s");
        CHECK(rt60 >= 30.0f);
    }
}

TEST_CASE("The loop saturates: a louder tone does not come out as a scaled copy", "[render]")
{
    // With the wet limiter idle and Shimmer at 0, the loop saturation is the
    // only stage whose effect depends on the level. Without it, the loud
    // render is the quiet one scaled, to within about 1e-6 (float rounding).
    constexpr float quietLevel = 0.001f;
    constexpr float loudLevel = 0.2f;
    const auto renderAt = [](float level)
    {
        auto input = costalejana::render::fadedIn(costalejana::render::sine(sampleRate, 6.0, 220.0),
                                                  sampleRate, 0.05);
        input.applyGain(level);
        return renderThroughProcessor(input, {
                                                 .sampleRate = sampleRate,
                                                 .blockSizes = BlockSizes::fixed(512),
                                                 .parameters =
                                                     {
                                                         {.id = "space", .value = 1.0f},
                                                         {.id = "shimmer", .value = 0.0f},
                                                         {.id = "mix", .value = 1.0f},
                                                     },
                                                 .changes = {},
                                             });
    };
    auto scaledQuiet = renderAt(quietLevel);
    scaledQuiet.applyGain(loudLevel / quietLevel);
    const auto loud = renderAt(loudLevel);
    requireLimiterIdle(loud);

    const auto peak = loud.getMagnitude(0, loud.getNumSamples());
    const auto difference = costalejana::render::maxAbsoluteDifference(loud, scaledQuiet);
    INFO("peak " << peak << ", largest difference " << difference);
    CHECK(difference > 0.001f * peak);
}

TEST_CASE("B9: mono and stereo input give decorrelated wet left and right", "[render]")
{
    const auto space = GENERATE(0.0f, 0.25f, 0.5f, 0.75f, 1.0f);
    const auto stereoInput = GENERATE(false, true);
    // Stereo input carries the same noise in both channels, as Live feeds a
    // mono source on a stereo track: the hardest case, since nothing in the
    // input itself tells left from right.
    INFO("space " << space << "; " << (stereoInput ? "stereo" : "mono") << " white noise, seed "
                  << noiseSeed << ", 3 s; Mix 1; blocks of 512");

    const auto mono = costalejana::render::whiteNoise(sampleRate, 3.0, noiseSeed);
    const auto output = renderThroughProcessor(
        stereoInput ? toStereo(mono) : mono,
        {
            .sampleRate = sampleRate,
            .blockSizes = BlockSizes::fixed(512),
            .parameters = {{.id = "mix", .value = 1.0f}, {.id = "space", .value = space}},
            .changes = {},
        });

    const auto coefficient = costalejana::render::correlation(output, 0, 1);
    INFO("correlation " << coefficient);
    // Absolute: a strongly negative correlation would cancel the reverb when
    // summed to mono (SPEC B9).
    CHECK(std::abs(coefficient) < 0.5f);
}

TEST_CASE("B10: the RT60 at 44.1, 88.2 and 96 kHz is within 10 % of the 48 kHz one",
          "[render][slow]")
{
    // The B5 half of B10 (Shimmer pitch at every rate) has its own test below.
    // Space 1 is left out: its RT60 only has a lower bound (B2)
    // and would need renders of over 90 s at each rate (PROCESS.md, slice 2
    // plan decisions).
    const auto space = GENERATE(0.0f, 0.25f, 0.5f, 0.75f);
    const auto expected =
        costalejana::macro::evaluate(costalejana::macro::spaceToDecaySeconds, space);
    const auto seconds = (1.5 * expected) + 1.0;

    const auto reference = impulseTail(sampleRate, seconds, space);
    requireLimiterIdle(reference);

    const auto rate = GENERATE(44100.0, 88200.0, 96000.0);
    INFO("space " << space << "; " << rate << " Hz against 48000 Hz; impulse at -20 dBFS, "
                  << "Shimmer 0, Mix 1, " << seconds << " s");
    const auto output = impulseTail(rate, seconds, space);
    requireLimiterIdle(output);

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto referenceRt60 = costalejana::render::rt60Seconds(reference, channel, sampleRate);
        const auto rt60 = costalejana::render::rt60Seconds(output, channel, rate);
        INFO("channel " << channel << ": RT60 " << rt60 << " s, at 48 kHz " << referenceRt60
                        << " s");
        CHECK(rt60 >= 0.9f * referenceRt60);
        CHECK(rt60 <= 1.1f * referenceRt60);
    }
}

namespace
{

// The frequencies a 220 Hz tone is shifted to, and how far the measured peak
// may lie from them (B5).
constexpr double octaveHz = 440.0;
constexpr double fifthHz = 329.6;
constexpr double pitchTolerance = 0.01;

// How far below the chosen voice the other one must stay (B5). Measured: 43 dB
// or more when it is silent (what is left is the edge of a tone of the second
// trip), 26 dB or less when it sounds at a tenth of the chosen one's gain.
constexpr double absentVoiceDb = 30.0;

// The search range around a shifted tone, a semitone and a half either way: far
// wider than the tolerance, so a detuned voice is found off pitch, and narrow
// enough to leave out every other tone of the loop. The nearest one is the
// fifth of the fifth (second trip), two semitones above the octave.
constexpr double semitoneAndAHalf = 1.090508; // 2^(1.5/12)

[[nodiscard]] double peakNearHz(const juce::AudioBuffer<float>& output, int channel, double rate,
                                double expectedHz)
{
    return costalejana::render::peakFrequencyHz(
        output, channel, rate, expectedHz / semitoneAndAHalf, expectedHz * semitoneAndAHalf);
}

[[nodiscard]] double levelNearHz(const juce::AudioBuffer<float>& output, int channel, double rate,
                                 double expectedHz)
{
    return costalejana::render::peakLevelDb(output, channel, rate, expectedHz / semitoneAndAHalf,
                                            expectedHz * semitoneAndAHalf);
}

// The voice Interval does not choose, at `otherHz`, must stay far below the
// chosen one, at `chosenHz`.
void checkVoiceAbsent(const juce::AudioBuffer<float>& output, int channel, double rate,
                      double chosenHz, double otherHz)
{
    const auto chosenDb = levelNearHz(output, channel, rate, chosenHz);
    const auto otherDb = levelNearHz(output, channel, rate, otherHz);
    INFO("chosen voice " << chosenDb << " dB, the other one " << otherDb << " dB");
    CHECK(otherDb <= chosenDb - absentVoiceDb);
}

// B5 on the whole processor at one sample rate: a sustained 220 Hz sine, wet
// only, the shifted tones its Interval choice must add, and the one it must not.
void checkShimmerPitch(double rate, float interval)
{
    constexpr double seconds = 6.0;
    INFO("interval " << interval << " (0 Octave, 1 Fifth, 2 Octave + Fifth); " << rate
                     << " Hz; 220 Hz sine at -20 dBFS faded in over 50 ms; Space 0.5, Shimmer 1, "
                     << "Mix 1; " << seconds << " s");
    auto input =
        costalejana::render::fadedIn(costalejana::render::sine(rate, seconds, 220.0), rate, 0.05);
    input.applyGain(0.1f);
    const auto output =
        renderThroughProcessor(input, {
                                          .sampleRate = rate,
                                          .blockSizes = BlockSizes::fixed(512),
                                          .parameters =
                                              {
                                                  {.id = "space", .value = 0.5f},
                                                  {.id = "shimmer", .value = 1.0f},
                                                  {.id = "interval", .value = interval},
                                                  {.id = "mix", .value = 1.0f},
                                              },
                                          .changes = {},
                                      });

    const auto hasOctave = interval != 1.0f;
    const auto hasFifth = interval != 0.0f;
    for (int channel = 0; channel < 2; ++channel)
    {
        INFO("channel " << channel);
        if (hasOctave)
        {
            CHECK_THAT(peakNearHz(output, channel, rate, octaveHz),
                       WithinRel(octaveHz, pitchTolerance));
        }
        if (hasFifth)
        {
            CHECK_THAT(peakNearHz(output, channel, rate, fifthHz),
                       WithinRel(fifthHz, pitchTolerance));
        }
        if (!hasFifth)
        {
            checkVoiceAbsent(output, channel, rate, octaveHz, fifthHz);
        }
        if (!hasOctave)
        {
            checkVoiceAbsent(output, channel, rate, fifthHz, octaveHz);
        }
    }
}

} // namespace

TEST_CASE("B5: Shimmer adds the octave, the fifth or both to a 220 Hz sine, within 1 %", "[render]")
{
    checkShimmerPitch(sampleRate, GENERATE(0.0f, 1.0f, 2.0f));
}

TEST_CASE("B10 (pitch): B5 holds at 44.1, 88.2 and 96 kHz", "[render][slow]")
{
    const auto rate = GENERATE(44100.0, 88200.0, 96000.0);
    checkShimmerPitch(rate, GENERATE(0.0f, 1.0f, 2.0f));
}

TEST_CASE("B7: changing Interval while sound is playing makes no click", "[render]")
{
    // One change per render, after two seconds of steady sound: in a render
    // with several changes the tones left over from earlier ones hid a hard
    // jump from the detector. For the same reason the tone is low (110 Hz)
    // and Space 0 is included: there the detector finds a jump of any of the
    // six changes (checked by mutation).
    const auto space = GENERATE(0.0f, 1.0f);
    const auto [from, to] =
        GENERATE(std::pair{0.0f, 1.0f}, std::pair{1.0f, 0.0f}, std::pair{0.0f, 2.0f},
                 std::pair{2.0f, 0.0f}, std::pair{1.0f, 2.0f}, std::pair{2.0f, 1.0f});
    INFO("interval " << from << " to " << to << " (0 Octave, 1 Fifth, 2 Octave + Fifth) at 2 s; "
                     << "space " << space << "; 110 Hz sine at -20 dBFS faded in over 50 ms; "
                     << "Shimmer 1, Mix 1; blocks of 512");

    auto input = costalejana::render::fadedIn(costalejana::render::sine(sampleRate, 3.0, 110.0),
                                              sampleRate, 0.05);
    input.applyGain(0.1f);
    const auto output = renderThroughProcessor(
        input, {
                   .sampleRate = sampleRate,
                   .blockSizes = BlockSizes::fixed(512),
                   .parameters =
                       {
                           {.id = "space", .value = space},
                           {.id = "shimmer", .value = 1.0f},
                           {.id = "interval", .value = from},
                           {.id = "mix", .value = 1.0f},
                       },
                   .changes = {{.atSeconds = 2.0, .id = "interval", .value = to}},
               });

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto clicks = costalejana::render::findClicks(output, channel, sampleRate);
        INFO("channel " << channel << ": " << clicks.size() << " clicks, first at sample "
                        << (clicks.empty() ? -1 : clicks.front()));
        CHECK(clicks.empty());
    }
}

TEST_CASE("S4: after the input stops the output falls below -100 dBFS within 2 x RT60 + 1 s",
          "[render][slow]")
{
    // S4 runs with Freeze off (its default): a frozen tail never falls, by
    // design.
    const auto space = GENERATE(0.0f, 0.5f, 1.0f);
    // The RT60 of the current setting is the Space curve's int_decay
    // (SPEC 2.4), the value S4 is written against.
    const auto rt60 = costalejana::macro::evaluate(costalejana::macro::spaceToDecaySeconds, space);
    constexpr double inputSeconds = 2.0;
    const auto deadlineSeconds = inputSeconds + (2.0 * rt60) + 1.0;
    // One more second after the deadline, so the check covers a stretch of
    // tail and not a single sample.
    const auto seconds = deadlineSeconds + 1.0;
    INFO("space " << space << ", int_decay " << rt60 << " s; 2 s of white noise peaking at "
                  << "0 dBFS, then silence; Freeze off, Mix 1; checked from " << deadlineSeconds
                  << " s to " << seconds << " s");

    auto input = costalejana::render::whiteNoise(sampleRate, seconds, noiseSeed);
    const auto inputSamples = static_cast<int>(std::lround(inputSeconds * sampleRate));
    input.clear(inputSamples, input.getNumSamples() - inputSamples);

    const auto output = renderThroughProcessor(input, {
                                                          .sampleRate = sampleRate,
                                                          .blockSizes = BlockSizes::fixed(512),
                                                          .parameters =
                                                              {
                                                                  {.id = "space", .value = space},
                                                                  {.id = "freeze", .value = 0.0f},
                                                                  {.id = "mix", .value = 1.0f},
                                                              },
                                                          .changes = {},
                                                      });

    const auto deadline = static_cast<int>(std::lround(deadlineSeconds * sampleRate));
    const auto ceiling = juce::Decibels::decibelsToGain(-100.0f, -200.0f);
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto peak = output.getMagnitude(channel, deadline, output.getNumSamples() - deadline);
        INFO("channel " << channel << ": peak " << juce::Decibels::gainToDecibels(peak, -400.0f)
                        << " dBFS");
        CHECK(peak < ceiling);
    }
}

namespace
{

// B12 on one fixture. Strict reading (author, 2026-12-22): all 15 settings of
// the fixture together, not each Shimmer value on its own. RMS over both
// channels together, over the whole fixture. One test case per fixture, so
// CTest runs the three renders side by side.
void checkAutoGainSpan(const std::string& fixture)
{
    constexpr std::array spaceAnchors{0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
    constexpr std::array shimmerValues{0.0f, 0.5f, 1.0f};
    constexpr float allowedSpanDb = 3.0f;

    const auto audio = costalejana::render::readWav(costalejana::render::fixturePath(fixture));
    REQUIRE_THAT(audio.sampleRate, WithinRel(sampleRate, 0.0));

    std::string levels;
    float quietestDb = std::numeric_limits<float>::max();
    float loudestDb = std::numeric_limits<float>::lowest();
    for (const auto shimmer : shimmerValues)
    {
        for (const auto space : spaceAnchors)
        {
            const auto output = renderThroughProcessor(
                audio.samples, {
                                   .sampleRate = sampleRate,
                                   .blockSizes = BlockSizes::fixed(512),
                                   .parameters =
                                       {
                                           {.id = "space", .value = space},
                                           {.id = "shimmer", .value = shimmer},
                                           {.id = "tone", .value = 0.5f},
                                           {.id = "interval", .value = 2.0f}, // Octave + Fifth
                                           {.id = "freeze", .value = 0.0f},
                                           {.id = "mix", .value = 1.0f},
                                       },
                                   .changes = {},
                               });
            const auto left = output.getRMSLevel(0, 0, output.getNumSamples());
            const auto right = output.getRMSLevel(1, 0, output.getNumSamples());
            const auto rmsDb = juce::Decibels::gainToDecibels(
                std::sqrt(((left * left) + (right * right)) / 2.0f), -200.0f);
            quietestDb = std::min(quietestDb, rmsDb);
            loudestDb = std::max(loudestDb, rmsDb);
            levels += "shimmer " + std::to_string(shimmer) + " space " + std::to_string(space) +
                      ": " + std::to_string(rmsDb) + " dBFS\n";
        }
    }

    INFO(fixture << "; Tone 0.5, Octave + Fifth, Mix 1, blocks of 512; wet RMS:\n" << levels);
    CHECK(loudestDb - quietestDb <= allowedSpanDb);
}

} // namespace

TEST_CASE("B12: auto gain keeps guitar_chord's wet RMS within 3 dB across Space and Shimmer",
          "[render][slow]")
{
    checkAutoGainSpan("guitar_chord.wav");
}

TEST_CASE("B12: auto gain keeps volca_drone's wet RMS within 3 dB across Space and Shimmer",
          "[render][slow]")
{
    checkAutoGainSpan("volca_drone.wav");
}

TEST_CASE("B12: auto gain keeps guitar_phrase's wet RMS within 3 dB across Space and Shimmer",
          "[render][slow]")
{
    checkAutoGainSpan("guitar_phrase.wav");
}

namespace
{

// B3 (SPEC 3.2) at one setting only (author, 2026-12-24): once frozen, Space
// no longer changes the pad beyond what was in the tank. The setting is that
// of the block 1 measurements.
constexpr float freezeHoldSpace = 0.75f;
constexpr double freezeHoldPlaySeconds = 6.0;
constexpr double freezeHoldMeasuredSeconds = 60.0;
constexpr double freezeHoldWindowSeconds = 2.0;

[[nodiscard]] double freezeHoldMeasureFromSeconds()
{
    return freezeHoldPlaySeconds + static_cast<double>(costalejana::macro::evaluate(
                                       costalejana::macro::spaceToFreezeSeconds, freezeHoldSpace));
}

// The first seconds of the fixture raised by `gainDb`, then silence (frozen,
// the input no longer reaches the pad anyway), with Freeze engaging when the
// fixture stops.
[[nodiscard]] juce::AudioBuffer<float> renderFrozenFixture(const std::string& fixture, float gainDb)
{
    // One spare window at the end, so the last measured one is whole.
    const auto renderLengthSeconds =
        freezeHoldMeasureFromSeconds() + freezeHoldMeasuredSeconds + freezeHoldWindowSeconds;
    const auto audio = costalejana::render::readWav(costalejana::render::fixturePath(fixture));
    const auto playSamples = static_cast<int>(freezeHoldPlaySeconds * sampleRate);
    if (std::lround(audio.sampleRate) != std::lround(sampleRate) ||
        audio.samples.getNumSamples() < playSamples)
    {
        throw std::runtime_error(fixture + ": not 48 kHz, or shorter than the played part");
    }

    juce::AudioBuffer<float> input(audio.samples.getNumChannels(),
                                   static_cast<int>(renderLengthSeconds * sampleRate));
    input.clear();
    for (int channel = 0; channel < input.getNumChannels(); ++channel)
    {
        input.copyFrom(channel, 0, audio.samples, channel, 0, playSamples);
    }
    input.applyGain(juce::Decibels::decibelsToGain(gainDb));

    return renderThroughProcessor(
        input, {
                   .sampleRate = sampleRate,
                   .blockSizes = BlockSizes::fixed(512),
                   .parameters =
                       {
                           {.id = "space", .value = freezeHoldSpace},
                           {.id = "shimmer", .value = 0.4f},
                           {.id = "tone", .value = 0.5f},
                           {.id = "interval", .value = 2.0f}, // Octave + Fifth
                           {.id = "freeze", .value = 0.0f},
                           {.id = "mix", .value = 1.0f},
                       },
                   .changes = {{.atSeconds = freezeHoldPlaySeconds, .id = "freeze", .value = 1.0f}},
               });
}

// How far the 2 s windows of one channel stray from the first one.
struct HoldDrift
{
    float firstRmsDb = 0.0f;
    float worstRmsDb = 0.0f;         // largest |RMS - first RMS|, in dB
    double worstCentroidDrift = 0.0; // largest |centroid / first centroid - 1|
    std::string windows;             // every window, for the failure message
};

[[nodiscard]] HoldDrift measureHoldDrift(const juce::AudioBuffer<float>& output, int channel)
{
    const auto windowSamples = static_cast<int>(freezeHoldWindowSeconds * sampleRate);
    const auto firstSample =
        static_cast<int>(std::ceil(freezeHoldMeasureFromSeconds() * sampleRate));
    const auto windowCount = static_cast<int>(freezeHoldMeasuredSeconds / freezeHoldWindowSeconds);

    HoldDrift drift;
    double firstCentroidHz = 0.0;
    for (int window = 0; window < windowCount; ++window)
    {
        juce::AudioBuffer<float> slice(1, windowSamples);
        slice.copyFrom(0, 0, output, channel, firstSample + (window * windowSamples),
                       windowSamples);
        const auto rmsDb =
            juce::Decibels::gainToDecibels(slice.getRMSLevel(0, 0, windowSamples), -200.0f);
        const auto centroidHz = costalejana::render::spectralCentroidHz(slice, 0, sampleRate);
        if (window == 0)
        {
            drift.firstRmsDb = rmsDb;
            firstCentroidHz = centroidHz;
        }
        drift.worstRmsDb = std::max(drift.worstRmsDb, std::abs(rmsDb - drift.firstRmsDb));
        drift.worstCentroidDrift =
            std::max(drift.worstCentroidDrift, std::abs((centroidHz / firstCentroidHz) - 1.0));
        drift.windows += std::to_string(window * freezeHoldWindowSeconds) +
                         " s: " + std::to_string(rmsDb) + " dBFS, " + std::to_string(centroidHz) +
                         " Hz\n";
    }
    return drift;
}

// B3 on one fixture: each 2 s window within 1 dB and 10 % centroid of the
// first, over 60 s from the end of the transition. One test case per
// fixture, so CTest runs the three renders side by side.
void checkFreezeHold(const std::string& fixture, float gainDb = 0.0f)
{
    const auto output = renderFrozenFixture(fixture, gainDb);
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto drift = measureHoldDrift(output, channel);
        INFO(fixture << " at " << gainDb << " dB, channel " << channel << "; "
                     << freezeHoldPlaySeconds << " s played, then Freeze; Space " << freezeHoldSpace
                     << ", Shimmer 0.4, Tone 0.5, Octave + Fifth, Mix 1, blocks of 512; "
                     << "2 s windows from the end of the transition:\n"
                     << drift.windows);
        // A pad to measure: the fixture filled the tank before Freeze.
        REQUIRE(drift.firstRmsDb > -60.0f);
        CHECK(drift.worstRmsDb <= 1.0f);
        CHECK(drift.worstCentroidDrift < 0.1);
    }
}

} // namespace

TEST_CASE("B3: a frozen guitar_chord holds its level and colour for 60 s", "[render][slow]")
{
    checkFreezeHold("guitar_chord.wav");
}

TEST_CASE("B3: a frozen volca_drone holds its level and colour for 60 s", "[render][slow]")
{
    checkFreezeHold("volca_drone.wav");
}

TEST_CASE("B3: a frozen guitar_phrase holds its level and colour for 60 s", "[render][slow]")
{
    checkFreezeHold("guitar_phrase.wav");
}

// SPEC 1.4, point 6: frozen, the saturation leaves the loop, or a loud pad
// would fade. At the recorded level the saturation barely acts, so B3 alone
// cannot see it: the loudest fixture, 12 dB up (input peak +5.9 dBFS), makes
// a saturation left in the frozen loop fail (2.2 dB), and the limiter of the
// wet output is not reached yet (its peak stays at -1 dBFS). At 0 dBFS peak
// (+6 dB) the fall stays under 1 dB, and at +24 dB the limiter hides it
// (block 4 measurements, 2026-12-24).
TEST_CASE("B3: a frozen volca_drone 12 dB up holds its level: no saturation in the frozen loop",
          "[render][slow]")
{
    checkFreezeHold("volca_drone.wav", 12.0f);
}

namespace
{

// B4 on one Freeze change (SPEC 3.2). A 110 Hz sine at -20 dBFS plays
// throughout, as in B7: a low, steady tone lets the click detector see a
// jump, and one change per render keeps the tones left by an earlier change
// from hiding it. The release render engages Freeze first and releases it
// 1 s after that transition ends, so the release is the only change then.
void checkFreezeChangeIsClickFree(float space, bool release)
{
    const auto transitionSeconds = static_cast<double>(
        costalejana::macro::evaluate(costalejana::macro::spaceToFreezeSeconds, space));
    const double engageAtSeconds = release ? 1.0 : 2.0;
    const auto releaseAtSeconds = engageAtSeconds + transitionSeconds + 1.0;
    const auto lastChangeSeconds = release ? releaseAtSeconds : engageAtSeconds;
    const auto renderLengthSeconds = lastChangeSeconds + transitionSeconds + 1.0;

    auto input = costalejana::render::fadedIn(
        costalejana::render::sine(sampleRate, renderLengthSeconds, 110.0), sampleRate, 0.05);
    input.applyGain(0.1f);
    std::vector<ParameterChange> changes{
        {.atSeconds = engageAtSeconds, .id = "freeze", .value = 1.0f},
    };
    if (release)
    {
        changes.push_back({.atSeconds = releaseAtSeconds, .id = "freeze", .value = 0.0f});
    }
    const auto output = renderThroughProcessor(input, {
                                                          .sampleRate = sampleRate,
                                                          .blockSizes = BlockSizes::fixed(512),
                                                          .parameters =
                                                              {
                                                                  {.id = "space", .value = space},
                                                                  {.id = "shimmer", .value = 0.5f},
                                                                  {.id = "tone", .value = 0.5f},
                                                                  {.id = "freeze", .value = 0.0f},
                                                                  {.id = "mix", .value = 1.0f},
                                                              },
                                                          .changes = changes,
                                                      });

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto clicks = costalejana::render::findClicks(output, channel, sampleRate);
        INFO((release ? "release" : "engage")
             << " at " << lastChangeSeconds << " s; space " << space
             << "; 110 Hz sine at -20 dBFS faded in over 50 ms; Shimmer 0.5, Tone 0.5, Mix 1; "
             << "blocks of 512; channel " << channel << ": " << clicks.size()
             << " clicks, first at sample " << (clicks.empty() ? -1 : clicks.front()));
        CHECK(clicks.empty());
    }
}

} // namespace

TEST_CASE("B4: engaging Freeze makes no click at Space 0, 0.5 and 1", "[render]")
{
    checkFreezeChangeIsClickFree(GENERATE(0.0f, 0.5f, 1.0f), false);
}

TEST_CASE("B4: releasing Freeze makes no click at Space 0, 0.5 and 1", "[render]")
{
    checkFreezeChangeIsClickFree(GENERATE(0.0f, 0.5f, 1.0f), true);
}
