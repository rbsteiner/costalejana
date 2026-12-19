#include "PluginProcessor.h"

#include "../dsp/SoftLimiter.h"
#include "MacroCurves.h"
#include "Parameters.h"
#include "State.h"

#include <algorithm>
#include <array>
#include <cmath>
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

// Ramp time of Space and Mix (SPEC 1.5; indicative, tuned by ear).
constexpr double smoothingSeconds = 0.030;

// Ramp time of int_size (SPEC 1.3; indicative): slow enough that a Space
// move glides the pitch instead of reading the lines backwards.
constexpr double sizeSmoothingSeconds = 1.0;

constexpr float halfPi = std::numbers::pi_v<float> * 0.5f;

[[nodiscard]] float decaySecondsFor(float spaceValue) noexcept
{
    return macro::evaluate(macro::spaceToDecaySeconds, spaceValue);
}

[[nodiscard]] float sizeFor(float spaceValue) noexcept
{
    return macro::evaluate(macro::spaceToSize, spaceValue);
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
      space(parameterState.getRawParameterValue(parameters::id::space)),
      mix(parameterState.getRawParameterValue(parameters::id::mix))
{
    jassert(space != nullptr);
    jassert(mix != nullptr);
}

void PluginProcessor::prepareToPlay(double sampleRate, int /*maximumExpectedSamplesPerBlock*/)
{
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

    // Kept fractional, so the ratios between the lengths hold at every rate.
    std::array<float, dsp::FdnTank::lineCount> tankLengthsSamples{};
    std::ranges::transform(tankLengthsMs, tankLengthsSamples.begin(), [samplesPerMs](double ms)
                           { return static_cast<float>(ms * samplesPerMs); });
    tank.prepare(tankLengthsSamples, sampleRate,
                 static_cast<float>(macro::deepestModulationMs * samplesPerMs),
                 macro::modulationRateHz);
    currentSampleRate = sampleRate;

    // Parameters set before playback (a restored session) apply at once,
    // without a ramp from the defaults.
    const auto rampSamples = rampSamplesFor(smoothingSeconds, sampleRate);
    spaceLevel.reset(rampSamples);
    spaceLevel.setCurrentAndTargetValue(space->load());
    sizeLevel.reset(rampSamplesFor(sizeSmoothingSeconds, sampleRate));
    sizeLevel.setCurrentAndTargetValue(sizeFor(space->load()));
    mixLevel.reset(rampSamples);
    mixLevel.setCurrentAndTargetValue(mix->load());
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
    spaceLevel.setTargetValue(space->load());
    sizeLevel.setTargetValue(sizeFor(space->load()));
    mixLevel.setTargetValue(mix->load());
    const auto samplesPerMs = static_cast<float>(currentSampleRate / 1000.0);

    const auto numSamples = static_cast<std::size_t>(buffer.getNumSamples());
    const std::span left(buffer.getWritePointer(0), numSamples);
    const std::span right(buffer.getWritePointer(1), numSamples);
    for (std::size_t sample = 0; sample < numSamples; ++sample)
    {
        // Sum to mono (SPEC 1.3). Mono input sits in both channels by now,
        // and (x + x) * 0.5 gives back x exactly.
        const auto input = (left[sample] + right[sample]) * 0.5f;

        // The smoothers can overshoot on a sharp reversal; every value must
        // stay within its curve's range (positive RT60, diffusion below 1,
        // size and depth within what the tank was prepared for).
        const auto spaceNow = std::clamp(spaceLevel.getNextValue(), 0.0f, 1.0f);
        const auto sizeNow = std::clamp(sizeLevel.getNextValue(), dsp::FdnTank::minimumSize, 1.0f);
        const auto diffusion = macro::evaluate(macro::spaceToDiffusion, spaceNow);
        const auto depthSamples =
            macro::evaluate(macro::spaceToModulationDepthMs, spaceNow) * samplesPerMs;

        const auto diffused = preDiffuser.process(input, diffusion);
        const auto reading = tank.read(sizeNow, decaySecondsFor(spaceNow), depthSamples);
        tank.write(diffused, reading.feedback);
        const auto wetLeft = dsp::softLimiter::process(reading.output.left);
        const auto wetRight = dsp::softLimiter::process(reading.output.right);

        // Equal-power crossfade (SPEC 1.3): Mix 0 is dry only, Mix 1 is wet only.
        // The dry gain is cos(mix * pi/2) written as sin((1 - mix) * pi/2): in
        // float, cos(pi/2) is -4.4e-8, not 0, and would leak dry at Mix 1.
        const auto mixNow = std::clamp(mixLevel.getNextValue(), 0.0f, 1.0f);
        const auto dryGain = std::sin((1.0f - mixNow) * halfPi);
        const auto wetGain = std::sin(mixNow * halfPi);
        left[sample] = (left[sample] * dryGain) + (wetLeft * wetGain);
        right[sample] = (right[sample] * dryGain) + (wetRight * wetGain);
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
// bouncing the track would cut it.
double PluginProcessor::getTailLengthSeconds() const
{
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
