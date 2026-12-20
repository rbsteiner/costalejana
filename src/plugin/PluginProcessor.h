#pragma once

#include "../dsp/FdnTank.h"
#include "../dsp/OnePoleFilter.h"
#include "../dsp/ParameterSmoother.h"
#include "../dsp/PreDiffuser.h"
#include "../dsp/ShimmerPath.h"
#include "../dsp/ToneFilter.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

namespace costalejana
{

// Slice 4 (SPEC 4.9): the wet path is pre-diffusion into an 8-line FDN tank,
// one line of which goes through the shimmer path and the loop chain on every
// trip, and then the wet output chain. Mix blends it with the dry input.
// Freeze has no effect yet.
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
    // Aims every smoother at the current parameter values.
    void updateSmootherTargets() noexcept;
    // One sample of the mono input in, the two wet outputs out, with every
    // smoother but Mix moved on by one sample.
    [[nodiscard]] dsp::FdnTank::StereoSample nextWetSample(float input) noexcept;
    // The shimmer path and the loop chain (SPEC 1.3), on one tank line.
    [[nodiscard]] float
    processLoopLine(float sample, const dsp::ToneFilter::Coefficients& toneCoefficients) noexcept;

    juce::AudioProcessorValueTreeState parameterState;
    // Owned by parameterState; read on the audio thread without locking.
    std::atomic<float>* space = nullptr;
    std::atomic<float>* shimmer = nullptr;
    std::atomic<float>* tone = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* interval = nullptr;

    dsp::PreDiffuser preDiffuser;
    dsp::FdnTank tank;
    dsp::ShimmerPath shimmerPath;
    dsp::ToneFilter loopToneFilter;
    dsp::OnePoleFilter loopDcBlocker;
    float dcBlockerCoefficient = 0.0f;
    float fixedHighPassCoefficient = 0.0f;
    dsp::ToneFilter leftToneFilter;
    dsp::ToneFilter rightToneFilter;

    // Space drives decay, diffusion and modulation depth through their curves,
    // evaluated per sample from this smoothed value.
    dsp::ParameterSmoother spaceLevel;
    // The line lengths glide much more slowly than everything else: a fast
    // length change would read the delay lines backwards (PROCESS.md, slice 2
    // decisions).
    dsp::ParameterSmoother sizeLevel;
    dsp::ParameterSmoother shimmerLevel;
    dsp::ParameterSmoother toneLevel;
    dsp::ParameterSmoother mixLevel;
    // Interval is a choice: what ramps is the gain of each voice.
    dsp::ParameterSmoother octaveGain;
    dsp::ParameterSmoother fifthGain;
    double currentSampleRate = 0.0;

    JUCE_LEAK_DETECTOR(PluginProcessor)
};

} // namespace costalejana
