#include "PluginProcessor.h"

#include "Parameters.h"
#include "State.h"

namespace costalejana
{

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameterState(*this, nullptr, "Costalejana", parameters::createLayout())
{
}

void PluginProcessor::prepareToPlay(double /*sampleRate*/, int /*maximumExpectedSamplesPerBlock*/)
{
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

    // With mono input JUCE passes a two-channel buffer whose second channel
    // does not hold input. The dry signal is copied there at unity gain, so
    // both outputs carry the untouched input (SPEC 1.2). Stereo input already
    // sits in place and is left as is.
    if (getMainBusNumInputChannels() == 1 && buffer.getNumChannels() > 1)
    {
        buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());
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

double PluginProcessor::getTailLengthSeconds() const
{
    return 0.0;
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
