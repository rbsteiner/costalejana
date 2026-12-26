#include "Fixtures.h"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace costalejana::render
{

namespace
{

constexpr std::uint16_t integerPcmFormat = 1;
constexpr std::uint16_t supportedBitsPerSample = 24;
constexpr std::size_t bytesPerSample = 3;
// The plugin is stereo, and the fixtures are mono or stereo (slice 5 review).
constexpr std::size_t maximumChannels = 2;
// A chunk size is 32 bits, so a data chunk cannot hold more frames than an
// int, which juce::AudioBuffer takes, can count: no runtime check is needed
// (slice 5 review).
static_assert(std::numeric_limits<std::uint32_t>::max() / bytesPerSample <=
                  static_cast<std::size_t>(std::numeric_limits<int>::max()),
              "a 32-bit data chunk must not hold more frames than an int can count");
// A 24-bit sample is a fraction of 2^23: -8388608 maps to -1 exactly.
constexpr float fullScale24Bit = 8388608.0f;

// RIFF stores every number little-endian, whatever the machine.
[[nodiscard]] std::uint32_t readLittleEndian(std::span<const std::byte> bytes, std::size_t offset,
                                             std::size_t width)
{
    if (offset + width > bytes.size())
    {
        throw std::runtime_error("WAV: truncated file");
    }
    std::uint32_t value = 0;
    for (std::size_t index = 0; index < width; ++index)
    {
        value |= std::to_integer<std::uint32_t>(bytes[offset + index]) << (8 * index);
    }
    return value;
}

[[nodiscard]] bool hasTag(std::span<const std::byte> bytes, std::size_t offset,
                          std::string_view tag)
{
    if (offset + tag.size() > bytes.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < tag.size(); ++index)
    {
        if (std::to_integer<char>(bytes[offset + index]) != tag[index])
        {
            return false;
        }
    }
    return true;
}

// Sign-extends a 24-bit two's complement value held in the low bits.
[[nodiscard]] float decodeSample24(std::uint32_t raw)
{
    constexpr std::uint32_t signBit = 0x800000;
    constexpr std::int32_t range = 0x1000000;
    auto value = static_cast<std::int32_t>(raw);
    if ((raw & signBit) != 0)
    {
        value -= range;
    }
    return static_cast<float>(value) / fullScale24Bit;
}

struct Format
{
    std::size_t channels = 0;
    double sampleRate = 0.0;
};

[[nodiscard]] Format decodeFormat(std::span<const std::byte> bytes, std::size_t offset,
                                  std::size_t size)
{
    constexpr std::size_t minimumFormatSize = 16;
    if (size < minimumFormatSize)
    {
        throw std::runtime_error("WAV: fmt chunk too short");
    }
    if (readLittleEndian(bytes, offset, 2) != integerPcmFormat)
    {
        throw std::runtime_error("WAV: only integer PCM is supported");
    }
    const auto channels = readLittleEndian(bytes, offset + 2, 2);
    const auto sampleRate = readLittleEndian(bytes, offset + 4, 4);
    if (readLittleEndian(bytes, offset + 14, 2) != supportedBitsPerSample)
    {
        throw std::runtime_error("WAV: only 24-bit samples are supported");
    }
    if (channels == 0 || sampleRate == 0)
    {
        throw std::runtime_error("WAV: no channels or no sample rate");
    }
    if (channels > maximumChannels)
    {
        throw std::runtime_error("WAV: more than 2 channels");
    }
    return {.channels = channels, .sampleRate = static_cast<double>(sampleRate)};
}

} // namespace

WavAudio decodeWav(std::span<const std::byte> bytes)
{
    constexpr std::size_t riffHeaderSize = 12;
    constexpr std::size_t chunkHeaderSize = 8;
    if (!hasTag(bytes, 0, "RIFF") || !hasTag(bytes, 8, "WAVE"))
    {
        throw std::runtime_error("WAV: not a RIFF/WAVE file");
    }

    std::optional<Format> format;
    for (std::size_t offset = riffHeaderSize; offset + chunkHeaderSize <= bytes.size();)
    {
        const std::size_t size = readLittleEndian(bytes, offset + 4, 4);
        const auto body = offset + chunkHeaderSize;
        if (size > bytes.size() - body)
        {
            throw std::runtime_error("WAV: truncated chunk");
        }

        if (hasTag(bytes, offset, "fmt "))
        {
            format = decodeFormat(bytes, body, size);
        }
        else if (hasTag(bytes, offset, "data"))
        {
            // The format must come first, as the RIFF/WAVE layout requires.
            if (!format)
            {
                throw std::runtime_error("WAV: data chunk before the fmt chunk");
            }
            const auto frameSize = format->channels * bytesPerSample;
            if (size % frameSize != 0)
            {
                throw std::runtime_error("WAV: data chunk does not hold whole frames");
            }
            const auto frames = size / frameSize;
            WavAudio audio{
                .samples = juce::AudioBuffer<float>(static_cast<int>(format->channels),
                                                    static_cast<int>(frames)),
                .sampleRate = format->sampleRate,
            };
            for (std::size_t frame = 0; frame < frames; ++frame)
            {
                for (std::size_t channel = 0; channel < format->channels; ++channel)
                {
                    const auto at = body + (frame * frameSize) + (channel * bytesPerSample);
                    audio.samples.setSample(
                        static_cast<int>(channel), static_cast<int>(frame),
                        decodeSample24(readLittleEndian(bytes, at, bytesPerSample)));
                }
            }
            return audio;
        }

        // Other chunks (JUNK, LIST, ...) are skipped. A chunk of odd size is
        // followed by one padding byte.
        offset = body + size + (size % 2);
    }
    throw std::runtime_error("WAV: no data chunk");
}

WavAudio readWav(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        throw std::runtime_error("WAV: cannot open " + path.string());
    }
    const std::vector<char> raw{std::istreambuf_iterator<char>(file),
                                std::istreambuf_iterator<char>()};
    return decodeWav(std::as_bytes(std::span(raw)));
}

std::filesystem::path fixturePath(std::string_view fileName)
{
    // Set by tools/render/CMakeLists.txt to the repository's tests/fixtures.
    return std::filesystem::path(COSTALEJANA_FIXTURES_DIR) / fileName;
}

} // namespace costalejana::render
