#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Finds a parameter by ID through the same interface a host uses, so tests
// check what the host sees. Returns nullptr when the ID does not exist.
[[nodiscard]] inline juce::RangedAudioParameter* findParameter(juce::AudioProcessor& processor,
                                                               const juce::String& parameterId)
{
    for (auto* parameter : processor.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
        if (ranged != nullptr && ranged->getParameterID() == parameterId)
        {
            return ranged;
        }
    }
    return nullptr;
}
