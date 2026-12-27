#include "PluginProcessor.h"

#include "../dsp/LoopSaturation.h"
#include "../dsp/PitchShifter.h"
#include "../dsp/SoftLimiter.h"
#include "MacroCurves.h"
#include "Parameters.h"
#include "State.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <numbers>
#include <span>

namespace costalejana
{

namespace
{

// Pre-diffusion delays (SPEC 1.3): at 48 kHz, 71, 109, 163 and 233 samples,
// distinct primes. They do not scale with Space.
constexpr std::array<double, dsp::PreDiffuser::stageCount> preDiffusionMs{
    1.4792,
    2.2708,
    3.3958,
    4.8542,
};

// FDN line lengths at size 1 (SPEC 1.3): log-spaced from 100 to 300 ms, each
// a prime number of samples at 48 kHz.
constexpr std::array<double, dsp::FdnTank::lineCount> tankLengthsMs{
    99.9792, 117.1458, 136.8542, 160.1458, 187.4792, 219.0208, 256.2708, 300.0208,
};

// The tank line that carries the shimmer path and the loop chain: the
// shortest (SPEC 1.3).
constexpr std::size_t shimmerLine = 0;

// Phase alignment of the pitch shifter (SPEC 1.3, indicative): how far a grain
// restart may move, and how much input it compares to choose where.
constexpr double grainSearchMs = 15.0;
constexpr double grainComparisonMs = 10.0;

// The sample rates prepareToPlay accepts: well beyond the supported 44.1 to
// 96 kHz (SPEC 1.5) on both sides, so no host rate in use is refused.
constexpr double lowestSampleRate = 8000.0;
constexpr double highestSampleRate = 384000.0;

// Ramp time of every parameter (SPEC 1.5; indicative, tuned by ear), the
// voice gains of Interval included.
constexpr double smoothingSeconds = 0.030;

constexpr float halfPi = std::numbers::pi_v<float> * 0.5f;

[[nodiscard]] float decaySecondsFor(float spaceValue) noexcept
{
    return macro::evaluate(macro::spaceToDecaySeconds, spaceValue);
}

// The voice gains of an Interval choice, in the order the parameter lists them
// (Parameters.cpp).
[[nodiscard]] dsp::ShimmerPath::VoiceGains voiceGainsFor(float intervalValue) noexcept
{
    switch (static_cast<int>(intervalValue))
    {
    case 1:
        return dsp::ShimmerPath::fifthGains;
    case 2:
        return dsp::ShimmerPath::octaveAndFifthGains;
    default:
        return dsp::ShimmerPath::octaveGains;
    }
}

// The live value of a parameter, readable on the audio thread.
[[nodiscard]] std::atomic<float>* rawValueOf(const juce::AudioProcessorValueTreeState& state,
                                             const char* parameterId)
{
    auto* value = state.getRawParameterValue(parameterId);
    jassert(value != nullptr);
    return value;
}

[[nodiscard]] int rampSamplesFor(double seconds, double sampleRate)
{
    return static_cast<int>(std::lround(seconds * sampleRate));
}

} // namespace

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameterState(*this, nullptr, "Costalejana", parameters::createLayout()),
      space(rawValueOf(parameterState, parameters::id::space)),
      shimmer(rawValueOf(parameterState, parameters::id::shimmer)),
      tone(rawValueOf(parameterState, parameters::id::tone)),
      mix(rawValueOf(parameterState, parameters::id::mix)),
      interval(rawValueOf(parameterState, parameters::id::interval)),
      freeze(rawValueOf(parameterState, parameters::id::freeze))
{
}

void PluginProcessor::prepareToPlay(double sampleRate, int /*maximumExpectedSamplesPerBlock*/)
{
    // A rate outside this range is refused: one that is not positive and
    // finite gives no buffer size, and one far from the supported rates (SPEC
    // 1.5) would size absurd buffers. Ignoring the call leaves the processor as
    // it was: unprepared, so audio passes untouched, or prepared for the last
    // valid rate. NaN passes every comparison as false, so it needs its own
    // check.
    if (!std::isfinite(sampleRate) || sampleRate < lowestSampleRate ||
        sampleRate > highestSampleRate)
    {
        return;
    }

    // Buffers are sized for this sample rate: a new rate always comes through
    // prepareToPlay again, which sizes them anew.
    const auto samplesPerMs = sampleRate / 1000.0;

    std::array<std::size_t, dsp::PreDiffuser::stageCount> preDiffusionSamples{};
    std::ranges::transform(preDiffusionMs, preDiffusionSamples.begin(),
                           [samplesPerMs](double ms)
                           {
                               const auto samples = std::lround(ms * samplesPerMs);
                               return static_cast<std::size_t>(std::max(samples, 1L));
                           });
    preDiffuser.prepare(preDiffusionSamples);

    // The shifter sets a floor for the grain. Only a sample rate far below the
    // supported ones (SPEC 1.5) reaches it.
    shimmerPath.prepare(
        std::max(static_cast<float>(macro::grainMs * samplesPerMs),
                 dsp::PitchShifter::minimumGrainSamples),
        static_cast<std::size_t>(std::lround(grainSearchMs * samplesPerMs)),
        static_cast<std::size_t>(std::max(std::lround(grainComparisonMs * samplesPerMs), 1L)));

    const auto rate = static_cast<float>(sampleRate);
    fixedHighPassCoefficient = dsp::OnePoleFilter::coefficientFor(macro::fixedHighPassHz, rate);
    for (auto* filter : {&loopToneFilter, &leftToneFilter, &rightToneFilter})
    {
        filter->reset();
    }

    // Kept fractional, so the ratios between the lengths hold at every rate.
    std::array<float, dsp::FdnTank::lineCount> tankLengthsSamples{};
    std::ranges::transform(tankLengthsMs, tankLengthsSamples.begin(), [samplesPerMs](double ms)
                           { return static_cast<float>(ms * samplesPerMs); });
    // Last of the buffers: processBlock takes a prepared tank as the sign that
    // everything else is prepared too.
    tank.prepare(tankLengthsSamples, sampleRate,
                 static_cast<float>(macro::deepestModulationMs * samplesPerMs),
                 macro::modulationRateHz);
    currentSampleRate = sampleRate;

    // Parameters set before playback (a restored session) apply at once,
    // without a ramp from the defaults.
    updateSmootherTargets();
    const auto rampSamples = rampSamplesFor(smoothingSeconds, sampleRate);
    for (auto* smoother :
         {&spaceLevel, &shimmerLevel, &toneLevel, &mixLevel, &octaveGain, &fifthGain})
    {
        smoother->reset(rampSamples);
    }

    // Freeze too starts where it is set, without a transition.
    freezeOn = isFreezeSet();
    freezeAmount.setCurrentAndTargetValue(freezeOn ? 1.0f : 0.0f);
    currentHold = freezeOn ? 1.0f : 0.0f;
    currentSpace = space->load();
    currentWetGainDb = macro::wetGainDb(currentSpace, shimmer->load());
    heldWetGainDb = currentWetGainDb;
}

void PluginProcessor::releaseResources() {}

// Mono in / stereo out and stereo in / stereo out (SPEC 1.2).
bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto input = layouts.getMainInputChannelSet();
    const auto output = layouts.getMainOutputChannelSet();

    return output == juce::AudioChannelSet::stereo() &&
           (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo());
}

void PluginProcessor::updateSmootherTargets() noexcept
{
    spaceLevel.setTargetValue(space->load());
    shimmerLevel.setTargetValue(shimmer->load());
    toneLevel.setTargetValue(tone->load());
    mixLevel.setTargetValue(mix->load());
    const auto voiceGains = voiceGainsFor(interval->load());
    octaveGain.setTargetValue(voiceGains.octave);
    fifthGain.setTargetValue(voiceGains.fifth);
}

bool PluginProcessor::isFreezeSet() const noexcept
{
    // A bool parameter holds 0 or 1; the middle splits any value between.
    return freeze->load() >= 0.5f;
}

void PluginProcessor::updateFreezeTarget() noexcept
{
    const auto freezeSet = isFreezeSet();
    if (freezeSet == freezeOn)
    {
        return;
    }
    freezeOn = freezeSet;
    // Read once per change: moving Space during the transition does not
    // change its length (author, 2026-12-23).
    const auto seconds = macro::evaluate(macro::spaceToFreezeSeconds, currentSpace);
    freezeAmount.setRampLength(rampSamplesFor(seconds, currentSampleRate));
    // The gain is (1 - hold) x table + hold x held. Captured only from rest
    // (hold 0, where the gain in effect is the table's): engaging again during
    // a release keeps the held gain, so the sum does not move. Capturing it
    // there would jump by hold x (1 - hold) x (table - held) (slice 5 review).
    if (freezeOn && currentHold <= 0.0f)
    {
        heldWetGainDb = currentWetGainDb;
    }
    freezeAmount.setTargetValue(freezeOn ? 1.0f : 0.0f);
}

dsp::FdnTank::StereoSample PluginProcessor::nextWetSample(float input) noexcept
{
    const auto sampleRate = static_cast<float>(currentSampleRate);

    // The smoothers can overshoot on a sharp reversal; every value must
    // stay within its curve's range (positive RT60, diffusion below 1,
    // depth within what the tank was prepared for).
    const auto spaceNow = std::clamp(spaceLevel.getNextValue(), 0.0f, 1.0f);
    currentSpace = spaceNow;
    // Weighted as (1 - hold) and hold everywhere, so that a hold of exactly 1
    // gives exactly the frozen values in float (SPEC 1.4).
    const auto hold = std::clamp(freezeAmount.getNextValue(), 0.0f, 1.0f);
    currentHold = hold;
    const auto release = 1.0f - hold;
    // Clamped like the rest: above 1 the amount would amplify the loop.
    const auto shimmerNow = std::clamp(shimmerLevel.getNextValue(), 0.0f, 1.0f);
    const auto toneNow = std::clamp(toneLevel.getNextValue(), 0.0f, 1.0f);
    const auto diffusion = macro::evaluate(macro::spaceToDiffusion, spaceNow);
    // The tank takes the modulation away itself as it holds.
    const auto depthSamples =
        macro::evaluate(macro::spaceToModulationDepthMs, spaceNow) * sampleRate / 1000.0f;
    const dsp::ToneFilter::Coefficients toneCoefficients{
        .fixedHighPass = fixedHighPassCoefficient,
        .lowCut = dsp::OnePoleFilter::coefficientFor(
            macro::evaluate(macro::toneToLowCutHz, toneNow), sampleRate),
        .highCut = dsp::OnePoleFilter::coefficientFor(
            macro::evaluate(macro::toneToHighCutHz, toneNow), sampleRate),
    };

    // The Freeze input gate sits after pre-diffusion, so that no allpass tail
    // keeps feeding a frozen, lossless tank (author, 2026-12-23).
    const auto gatedInput = release * preDiffuser.process(input, diffusion);
    auto reading = tank.read(macro::tankSize, decaySecondsFor(spaceNow), depthSamples, hold);
    reading.feedback[shimmerLine] =
        processLoopLine(reading.feedback[shimmerLine], shimmerNow, toneCoefficients, hold);
    tank.write(gatedInput, reading.feedback);

    // Space and Shimmer are smoothed, so the gain follows them without a jump.
    // While frozen it holds the gain captured when Freeze first engaged from
    // rest (hold 0); engaging again during a release keeps that gain
    // (updateFreezeTarget).
    currentWetGainDb = (release * macro::wetGainDb(spaceNow, shimmerNow)) + (hold * heldWetGainDb);
    const auto autoGain = std::pow(10.0f, currentWetGainDb / 20.0f);
    return {
        .left = dsp::softLimiter::process(
            leftToneFilter.process(reading.output.left, toneCoefficients) * autoGain),
        .right = dsp::softLimiter::process(
            rightToneFilter.process(reading.output.right, toneCoefficients) * autoGain),
    };
}

float PluginProcessor::processLoopLine(float sample, float shimmerNow,
                                       const dsp::ToneFilter::Coefficients& toneCoefficients,
                                       float hold) noexcept
{
    const auto release = 1.0f - hold;
    // Clamped like the rest: above 1 a gain would amplify the loop.
    const dsp::ShimmerPath::VoiceGains voiceGains{
        .octave = std::clamp(octaveGain.getNextValue(), 0.0f, 1.0f),
        .fifth = std::clamp(fifthGain.getNextValue(), 0.0f, 1.0f),
    };
    // Frozen, the shimmer path leaves the loop: the pad holds still.
    const auto shimmered = shimmerPath.process(
        sample, release * macro::evaluate(macro::shimmerToAmount, shimmerNow), voiceGains);
    // Frozen, the Tone tilt, the fixed high-pass and the saturation are
    // crossfaded out: in a lossless loop they would keep taking energy away.
    // They keep running, so releasing Freeze does not jump. No DC blocker:
    // the fixed high-pass runs before the saturation, and the wet output
    // chain removes the DC left in the lines (SPEC 1.3).
    const auto toned = loopToneFilter.process(shimmered, toneCoefficients);
    const auto saturated = dsp::loopSaturation::process(toned, macro::loopSaturationDrive);
    return (release * saturated) + (hold * shimmered);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                   juce::MidiBuffer& /*midiMessages*/) noexcept
    [[clang::nonblocking]]
{
    const juce::ScopedNoDenormals noDenormals;

    // A host that breaks its contract (no prepareToPlay yet, or a buffer
    // without the stereo output this processor declares) gets its audio back
    // untouched instead of an out-of-bounds write.
    if (!tank.isPrepared() || buffer.getNumChannels() < 2)
    {
        return;
    }

    // With mono input JUCE passes a two-channel buffer whose second channel
    // does not hold input. The dry signal is copied there at unity gain, so
    // both outputs carry the untouched input (SPEC 1.2). Stereo input already
    // sits in place and is left as is.
    if (getMainBusNumInputChannels() == 1)
    {
        buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());
    }

    // Parameters change between blocks; the smoothers spread each change over
    // their ramp time, sample by sample.
    updateSmootherTargets();
    updateFreezeTarget();

    const auto numSamples = static_cast<std::size_t>(buffer.getNumSamples());
    const std::span left(buffer.getWritePointer(0), numSamples);
    const std::span right(buffer.getWritePointer(1), numSamples);
    for (std::size_t sample = 0; sample < numSamples; ++sample)
    {
        // Sum to mono (SPEC 1.3). Mono input sits in both channels by now,
        // and (x + x) * 0.5 gives back x exactly.
        const auto input = (left[sample] + right[sample]) * 0.5f;
        const auto wet = nextWetSample(input);

        // Equal-power crossfade (SPEC 1.3): Mix 0 is dry only, Mix 1 is wet only.
        // The dry gain is cos(mix * pi/2) written as sin((1 - mix) * pi/2): in
        // float, cos(pi/2) is -4.4e-8, not 0, and would leak dry at Mix 1.
        const auto mixNow = std::clamp(mixLevel.getNextValue(), 0.0f, 1.0f);
        const auto dryGain = std::sin((1.0f - mixNow) * halfPi);
        const auto wetGain = std::sin(mixNow * halfPi);
        left[sample] = (left[sample] * dryGain) + (wet.left * wetGain);
        right[sample] = (right[sample] * dryGain) + (wet.right * wetGain);
    }
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    // JUCE's API requires an owning raw pointer here; the host wrapper takes
    // ownership of the editor (CLAUDE.md exception).
    return new juce::GenericAudioProcessorEditor(*this); // NOLINT(cppcoreguidelines-owning-memory)
}

bool PluginProcessor::hasEditor() const
{
    return true;
}

const juce::String PluginProcessor::getName() const
{
    return JucePlugin_Name;
}

bool PluginProcessor::acceptsMidi() const
{
    return false;
}

bool PluginProcessor::producesMidi() const
{
    return false;
}

// Twice the current RT60 of Space: S4 expects the tail below -100 dBFS by
// then, while at one RT60 (-60 dB) it can still be heard, and a host
// bouncing the track would cut it. Frozen, the pad never ends (the JUCE VST3
// wrapper reports an infinite tail as kInfiniteTail).
double PluginProcessor::getTailLengthSeconds() const
{
    if (isFreezeSet())
    {
        return std::numeric_limits<double>::infinity();
    }
    return 2.0 * static_cast<double>(decaySecondsFor(space->load()));
}

// No program support: the host sees a single, unnamed program.
int PluginProcessor::getNumPrograms()
{
    return 1;
}

int PluginProcessor::getCurrentProgram()
{
    return 0;
}

void PluginProcessor::setCurrentProgram(int /*index*/) {}

const juce::String PluginProcessor::getProgramName(int /*index*/)
{
    return {};
}

void PluginProcessor::changeProgramName(int /*index*/, const juce::String& /*newName*/) {}

void PluginProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (const auto xml = parameterState.copyState().createXml())
    {
        copyXmlToBinary(*xml, destData);
    }
}

void PluginProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    state::restore(*this, parameterState.state.getType(), data, sizeInBytes);
}

} // namespace costalejana

// JUCE's API requires an owning raw pointer here; the plugin wrapper takes
// ownership of the processor (CLAUDE.md exception).
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new costalejana::PluginProcessor(); // NOLINT(cppcoreguidelines-owning-memory)
}
