#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace costalejana::parameters
{

// Parameter IDs are a public contract (SPEC 2.2): hosts store automation and
// sessions by ID. Never rename or remove one.
namespace id
{
inline constexpr const char* space = "space";
inline constexpr const char* shimmer = "shimmer";
inline constexpr const char* tone = "tone";
inline constexpr const char* mix = "mix";
inline constexpr const char* interval = "interval";
inline constexpr const char* freeze = "freeze";
} // namespace id

// The six user parameters (SPEC 2.2).
[[nodiscard]] juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

} // namespace costalejana::parameters
