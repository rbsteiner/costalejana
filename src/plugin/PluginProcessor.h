#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace costalejana
{

// Walking skeleton (SPEC 4.9, slice 0): the output is always the dry input,
// whatever the parameters say.
class PluginProcessor final : public juce::AudioProcessor
{
public:
    PluginProcessor();
    ~PluginProcessor() override = default;

    // The host owns exactly one instance through a pointer; it is never copied
    // or moved.
    PluginProcessor(const PluginProcessor&) = delete;
    PluginProcessor& operator=(const PluginProcessor&) = delete;
    PluginProcessor(PluginProcessor&&) = delete;
    PluginProcessor& operator=(PluginProcessor&&) = delete;

    void prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

    // nonblocking marks the real-time context: RealtimeSanitizer (rtsan
    // preset) fails on any allocation, lock or blocking call made inside it.
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) noexcept
        [[clang::nonblocking]] override;
    // Keeps JUCE's double-precision overload visible; it is never used because
    // the processor does not declare double-precision support.
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

private:
    // Declared but without effect on the audio yet (SPEC 4.9, slice 0).
    juce::AudioProcessorValueTreeState parameterState;

    JUCE_LEAK_DETECTOR(PluginProcessor)
};

} // namespace costalejana
