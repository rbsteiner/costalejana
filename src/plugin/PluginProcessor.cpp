#include "PluginProcessor.h"

#include "../dsp/LoopGain.h"
#include "../dsp/SoftLimiter.h"
#include "MacroCurves.h"
#include "Parameters.h"
#include "State.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace costalejana
{

namespace
{

// One trip around the loop. 100 ms would put 220 Hz, the B6 and S6 test tone,
// on a resonance peak of the comb (PROCESS.md, slice 1 plan decisions).
constexpr float loopSeconds = 0.097f;

// Ramp time of the loop gain and Mix (SPEC 1.5; indicative, tuned by
// ear).
constexpr double smoothingSeconds = 0.030;

// The delay buffer is sized for the highest supported rate (SPEC 1.5), or the
// current one if a host goes beyond it.
constexpr double maximumSupportedSampleRate = 96000.0;

constexpr float halfPi = std::numbers::pi_v<float> * 0.5f;

[[nodiscard]] float decaySecondsFor(float spaceValue) noexcept
{
    return macro::evaluate(macro::spaceToDecaySeconds, spaceValue);
}

[[nodiscard]] float loopGainFor(float spaceValue) noexcept
{
    return dsp::loopGainForDecay(loopSeconds, decaySecondsFor(spaceValue));
}

[[nodiscard]] std::size_t samplesFor(float seconds, double sampleRate)
{
    return static_cast<std::size_t>(std::lround(static_cast<double>(seconds) * sampleRate));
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
    loop.prepare(samplesFor(loopSeconds, std::max(sampleRate, maximumSupportedSampleRate)));
    loop.setDelay(samplesFor(loopSeconds, sampleRate));

    // Parameters set before playback (a restored session) apply at once,
    // without a ramp from the defaults.
    const auto rampSamples = static_cast<int>(std::lround(smoothingSeconds * sampleRate));
    loopGain.reset(rampSamples);
    loopGain.setCurrentAndTargetValue(loopGainFor(space->load()));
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
    if (!loop.isPrepared() || buffer.getNumChannels() < 2)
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
    // smoothingSeconds, sample by sample.
    loopGain.setTargetValue(loopGainFor(space->load()));
    const auto lowestLoopGain = loopGainFor(0.0f);
    const auto highestLoopGain = loopGainFor(1.0f);
    mixLevel.setTargetValue(mix->load());

    const auto numSamples = static_cast<std::size_t>(buffer.getNumSamples());
    const std::span left(buffer.getWritePointer(0), numSamples);
    const std::span right(buffer.getWritePointer(1), numSamples);
    for (std::size_t sample = 0; sample < numSamples; ++sample)
    {
        // Sum to mono (SPEC 1.3). Mono input sits in both channels by now,
        // and (x + x) * 0.5 gives back x exactly.
        const auto input = (left[sample] + right[sample]) * 0.5f;
        // The smoother can overshoot on a sharp reversal; the loop gain must
        // stay within the curve's range, below 1.
        const auto gainNow = std::clamp(loopGain.getNextValue(), lowestLoopGain, highestLoopGain);
        const auto wet = dsp::softLimiter::process(loop.process(input, gainNow));

        // Equal-power crossfade (SPEC 1.3): Mix 0 is dry only, Mix 1 is wet only.
        // The dry gain is cos(mix * pi/2) written as sin((1 - mix) * pi/2): in
        // float, cos(pi/2) is -4.4e-8, not 0, and would leak dry at Mix 1.
        const auto mixNow = std::clamp(mixLevel.getNextValue(), 0.0f, 1.0f);
        const auto dryGain = std::sin((1.0f - mixNow) * halfPi);
        const auto wetGain = std::sin(mixNow * halfPi);
        // The wet signal is mono, copied to both channels (decorrelation is
        // slice 2).
        left[sample] = (left[sample] * dryGain) + (wet * wetGain);
        right[sample] = (right[sample] * dryGain) + (wet * wetGain);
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
