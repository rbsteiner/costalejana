#pragma once

#include "../dsp/FdnTank.h"
#include "../dsp/ParameterSmoother.h"
#include "../dsp/PreDiffuser.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

namespace costalejana
{

// Slice 2 (SPEC 4.9): the wet path is pre-diffusion into an 8-line FDN tank
// whose decay, size, diffusion and modulation follow Space, mixed with the
// dry input by Mix. Shimmer, Tone, Interval and Freeze have no effect yet.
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
    juce::AudioProcessorValueTreeState parameterState;
    // Owned by parameterState; read on the audio thread without locking.
    std::atomic<float>* space = nullptr;
    std::atomic<float>* mix = nullptr;

    dsp::PreDiffuser preDiffuser;
    dsp::FdnTank tank;
    // Space drives decay, diffusion and modulation depth through their curves,
    // evaluated per sample from this smoothed value.
    dsp::ParameterSmoother spaceLevel;
    // The line lengths glide much more slowly than everything else: a fast
    // length change would read the delay lines backwards (PROCESS.md, slice 2
    // decisions).
    dsp::ParameterSmoother sizeLevel;
    dsp::ParameterSmoother mixLevel;
    double currentSampleRate = 0.0;

    JUCE_LEAK_DETECTOR(PluginProcessor)
};

} // namespace costalejana
