#include "render/Fixtures.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string_view>
#include <vector>

// The test-only WAV reader (tools/render/Fixtures.h).

namespace
{

using Catch::Matchers::WithinAbs;

// Builds a WAV file in memory, chunk by chunk, so each test shows the bytes it
// feeds the reader.
class WavBuilder
{
public:
    WavBuilder& tag(std::string_view text)
    {
        for (const char character : text)
        {
            bytes.push_back(static_cast<std::byte>(character));
        }
        return *this;
    }

    WavBuilder& number(std::uint32_t value, std::size_t width)
    {
        for (std::size_t index = 0; index < width; ++index)
        {
            bytes.push_back(static_cast<std::byte>((value >> (8 * index)) & 0xFFU));
        }
        return *this;
    }

    WavBuilder& riffHeader()
    {
        // The RIFF size is not checked by the reader; 0 keeps the tests short.
        return tag("RIFF").number(0, 4).tag("WAVE");
    }

    WavBuilder& formatChunk(std::uint32_t formatTag, std::uint32_t channels,
                            std::uint32_t sampleRate, std::uint32_t bitsPerSample)
    {
        const auto blockAlign = channels * bitsPerSample / 8;
        return tag("fmt ")
            .number(16, 4)
            .number(formatTag, 2)
            .number(channels, 2)
            .number(sampleRate, 4)
            .number(sampleRate * blockAlign, 4)
            .number(blockAlign, 2)
            .number(bitsPerSample, 2);
    }

    WavBuilder& dataChunk(std::initializer_list<std::uint32_t> samples24)
    {
        tag("data").number(static_cast<std::uint32_t>(samples24.size() * 3), 4);
        for (const auto sample : samples24)
        {
            number(sample, 3);
        }
        return *this;
    }

    [[nodiscard]] std::span<const std::byte> view() const { return bytes; }

private:
    std::vector<std::byte> bytes;
};

} // namespace

TEST_CASE("WAV reader: 24-bit stereo samples come out interleaved, signed and scaled",
          "[unit][render]")
{
    WavBuilder wav;
    wav.riffHeader()
        .formatChunk(1, 2, 48000, 24)
        // Frames of left, right: full scale negative and zero, then half
        // scale positive and the largest positive value.
        .dataChunk({0x800000, 0x000000, 0x400000, 0x7FFFFF});

    const auto audio = costalejana::render::decodeWav(wav.view());

    CHECK_THAT(audio.sampleRate, WithinAbs(48000.0, 0.0));
    REQUIRE(audio.samples.getNumChannels() == 2);
    REQUIRE(audio.samples.getNumSamples() == 2);
    CHECK_THAT(audio.samples.getSample(0, 0), WithinAbs(-1.0, 0.0));
    CHECK_THAT(audio.samples.getSample(1, 0), WithinAbs(0.0, 0.0));
    CHECK_THAT(audio.samples.getSample(0, 1), WithinAbs(0.5, 0.0));
    CHECK_THAT(audio.samples.getSample(1, 1), WithinAbs(8388607.0 / 8388608.0, 1e-9));
}

TEST_CASE("WAV reader: chunks before the data are skipped, odd sizes with their padding byte",
          "[unit][render]")
{
    WavBuilder wav;
    wav.riffHeader()
        .tag("JUNK")
        .number(3, 4)
        .number(0, 3)
        .number(0, 1) // padding byte after an odd-sized chunk
        .formatChunk(1, 1, 44100, 24)
        .dataChunk({0xC00000}); // -0.5

    const auto audio = costalejana::render::decodeWav(wav.view());

    CHECK_THAT(audio.sampleRate, WithinAbs(44100.0, 0.0));
    REQUIRE(audio.samples.getNumSamples() == 1);
    CHECK_THAT(audio.samples.getSample(0, 0), WithinAbs(-0.5, 0.0));
}

namespace
{

struct BrokenWav
{
    const char* problem = "";
    WavBuilder wav;
};

[[nodiscard]] std::vector<BrokenWav> brokenWavFiles()
{
    std::vector<BrokenWav> files(8);
    files[0].problem = "16-bit samples";
    files[0].wav.riffHeader().formatChunk(1, 1, 48000, 16).tag("data").number(2, 4).number(0, 2);
    files[1].problem = "floating-point samples";
    files[1].wav.riffHeader().formatChunk(3, 1, 48000, 24).dataChunk({0});
    files[2].problem = "not a WAVE file";
    files[2].wav.tag("RIFF").number(0, 4).tag("AVI ");
    files[3].problem = "data before fmt";
    files[3].wav.riffHeader().dataChunk({0}).formatChunk(1, 1, 48000, 24);
    files[4].problem = "no data chunk";
    files[4].wav.riffHeader().formatChunk(1, 1, 48000, 24);
    files[5].problem = "data chunk longer than the file";
    files[5].wav.riffHeader().formatChunk(1, 1, 48000, 24).tag("data").number(30, 4).number(0, 3);
    files[6].problem = "data chunk that does not hold whole frames";
    files[6].wav.riffHeader().formatChunk(1, 2, 48000, 24).dataChunk({0});
    files[7].problem = "more than 2 channels";
    files[7].wav.riffHeader().formatChunk(1, 3, 48000, 24).dataChunk({0, 0, 0});
    return files;
}

} // namespace

TEST_CASE("WAV reader: anything but 24-bit integer PCM, or a broken file, throws", "[unit][render]")
{
    for (const auto& file : brokenWavFiles())
    {
        INFO(file.problem);
        CHECK_THROWS_AS(costalejana::render::decodeWav(file.wav.view()), std::runtime_error);
    }
}

TEST_CASE("WAV reader: the recorded fixtures read as 48 kHz stereo of the expected length",
          "[unit][render]")
{
    struct Expected
    {
        const char* fileName;
        int frames;
    };
    // Lengths from the data chunk sizes: bytes / (2 channels x 3 bytes).
    const auto expected = GENERATE(Expected{.fileName = "guitar_chord.wav", .frames = 857344},
                                   Expected{.fileName = "volca_drone.wav", .frames = 1028096},
                                   Expected{.fileName = "guitar_phrase.wav", .frames = 897537});
    INFO(expected.fileName);

    const auto audio =
        costalejana::render::readWav(costalejana::render::fixturePath(expected.fileName));

    CHECK_THAT(audio.sampleRate, WithinAbs(48000.0, 0.0));
    CHECK(audio.samples.getNumChannels() == 2);
    CHECK(audio.samples.getNumSamples() == expected.frames);
    CHECK(audio.samples.getMagnitude(0, audio.samples.getNumSamples()) > 0.0f);
}
