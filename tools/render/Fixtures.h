#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <cstddef>
#include <filesystem>
#include <span>
#include <string_view>

// The recorded fixtures in tests/fixtures/ (SPEC 4.3), read for the render
// tests. Only what those files use is supported: an uncompressed RIFF/WAVE
// file with 24-bit integer PCM. Anything else throws std::runtime_error, so a
// fixture saved in another format stops the test instead of being misread.
// Tests only: the plugin never reads audio files.
namespace costalejana::render
{

struct WavAudio
{
    juce::AudioBuffer<float> samples; // one channel per channel of the file
    double sampleRate = 0.0;
};

// Decodes the bytes of a whole WAV file. Samples come out in [-1, 1).
[[nodiscard]] WavAudio decodeWav(std::span<const std::byte> bytes);

// Reads and decodes a WAV file.
[[nodiscard]] WavAudio readWav(const std::filesystem::path& path);

// The path of a fixture by file name, such as "guitar_chord.wav".
[[nodiscard]] std::filesystem::path fixturePath(std::string_view fileName);

} // namespace costalejana::render
