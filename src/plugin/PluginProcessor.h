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

// The wet path is pre-diffusion into an 8-line FDN tank, one line of which
// goes through the shimmer path and the loop chain on every trip, and then
// the wet output chain. Mix blends it with the dry input. Freeze holds the
// tank's content as an endless pad (SPEC 1.4).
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
    // Starts the Freeze transition when Freeze changes.
    void updateFreezeTarget() noexcept;
    // Freeze as the parameter sets it now, transition aside.
    [[nodiscard]] bool isFreezeSet() const noexcept;
    // One sample of the mono input in, the two wet outputs out, with every
    // smoother but Mix moved on by one sample.
    [[nodiscard]] dsp::FdnTank::StereoSample nextWetSample(float input) noexcept;
    // The shimmer path and the loop chain (SPEC 1.3), on one tank line.
    // `hold` is the Freeze amount, 0 free and 1 frozen.
    [[nodiscard]] float processLoopLine(float sample, float shimmerNow,
                                        const dsp::ToneFilter::Coefficients& toneCoefficients,
                                        float hold) noexcept;

    juce::AudioProcessorValueTreeState parameterState;
    // Owned by parameterState; read on the audio thread without locking.
    std::atomic<float>* space = nullptr;
    std::atomic<float>* shimmer = nullptr;
    std::atomic<float>* tone = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* interval = nullptr;
    std::atomic<float>* freeze = nullptr;

    dsp::PreDiffuser preDiffuser;
    dsp::FdnTank tank;
    dsp::ShimmerPath shimmerPath;
    dsp::ToneFilter loopToneFilter;
    float fixedHighPassCoefficient = 0.0f;
    dsp::ToneFilter leftToneFilter;
    dsp::ToneFilter rightToneFilter;

    // Space drives decay, diffusion and modulation depth through their curves,
    // evaluated per sample from this smoothed value.
    dsp::ParameterSmoother spaceLevel;
    dsp::ParameterSmoother shimmerLevel;
    dsp::ParameterSmoother toneLevel;
    dsp::ParameterSmoother mixLevel;
    // Interval is a choice: what ramps is the gain of each voice.
    dsp::ParameterSmoother octaveGain;
    dsp::ParameterSmoother fifthGain;
    // Freeze, from 0 (free) to 1 (frozen), over the transition time that
    // Space sets at the moment Freeze changes (SPEC 1.4).
    dsp::ParameterSmoother freezeAmount;
    bool freezeOn = false;
    // The hold on the last sample, from 0 (free) to 1 (frozen).
    float currentHold = 0.0f;
    // Space as last used, which sets the length of the next Freeze transition.
    float currentSpace = 0.0f;
    // The auto gain in dB on the last sample, and the gain the frozen pad
    // keeps: moving Space or Shimmer while frozen leaves its level alone.
    float currentWetGainDb = 0.0f;
    float heldWetGainDb = 0.0f;
    double currentSampleRate = 0.0;

    JUCE_LEAK_DETECTOR(PluginProcessor)
};

} // namespace costalejana
