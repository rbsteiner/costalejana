#include "Metrics.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace costalejana::render
{

namespace
{

[[nodiscard]] bool sameShape(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    return a.getNumChannels() == b.getNumChannels() && a.getNumSamples() == b.getNumSamples();
}

// Sum of squares and plain sum of samples [start, start + count) of one
// channel, in double so that long renders do not lose precision. Infinity when
// any sample is not finite.
struct Sums
{
    double squares = 0.0;
    double values = 0.0;
};

[[nodiscard]] Sums sumsOf(const juce::AudioBuffer<float>& buffer, int channel, int start, int count)
{
    Sums sums;
    for (int sample = start; sample < start + count; ++sample)
    {
        const auto value = static_cast<double>(buffer.getSample(channel, sample));
        if (!std::isfinite(value))
        {
            constexpr auto infinity = std::numeric_limits<double>::infinity();
            return {.squares = infinity, .values = infinity};
        }
        sums.squares += value * value;
        sums.values += value;
    }
    return sums;
}

// x[n] - 3x[n-1] + 3x[n-2] - x[n-3], the third difference. The first three
// samples have no full history and are left at zero.
[[nodiscard]] juce::AudioBuffer<float> thirdDifference(const juce::AudioBuffer<float>& buffer,
                                                       int channel)
{
    const auto numSamples = buffer.getNumSamples();
    juce::AudioBuffer<float> difference(1, numSamples);
    difference.clear();
    for (int sample = 3; sample < numSamples; ++sample)
    {
        const auto at = [&](int offset) { return buffer.getSample(channel, sample - offset); };
        difference.setSample(0, sample, at(0) - (3.0f * at(1)) + (3.0f * at(2)) - at(3));
    }
    return difference;
}

// Median of the windows within `radius` of `centre`, the centre itself left
// out. Near the ends of the signal there are fewer neighbours.
[[nodiscard]] float medianAround(std::span<const float> values, std::size_t centre,
                                 std::size_t radius)
{
    const auto first = centre - std::min(centre, radius);
    const auto last = std::min(values.size() - 1, centre + radius);
    std::vector<float> neighbours;
    for (auto index = first; index <= last; ++index)
    {
        if (index != centre)
        {
            neighbours.push_back(values[index]);
        }
    }
    if (neighbours.empty())
    {
        return 0.0f;
    }
    const auto middle = neighbours.begin() + static_cast<std::ptrdiff_t>(neighbours.size() / 2);
    std::nth_element(neighbours.begin(), middle, neighbours.end());
    return *middle;
}

// In-place discrete Fourier transform of a power-of-two number of values
// (iterative radix-2 Cooley-Tukey): O(n log n) instead of the O(n^2) of the
// plain sum, which makes long renders affordable in the debug build.
void fourierTransform(std::vector<std::complex<double>>& values)
{
    const auto size = values.size();
    // Reorder into bit-reversed index order, so that each pass below can
    // combine neighbouring blocks in place.
    for (std::size_t index = 1, reversed = 0; index < size; ++index)
    {
        auto bit = size >> 1U;
        for (; (reversed & bit) != 0; bit >>= 1U)
        {
            reversed ^= bit;
        }
        reversed ^= bit;
        if (index < reversed)
        {
            std::swap(values[index], values[reversed]);
        }
    }
    // Each pass merges pairs of transforms of length `half` into one of
    // length `2 * half` (the "butterfly").
    for (std::size_t half = 1; half < size; half <<= 1U)
    {
        const auto step = std::polar(1.0, -std::numbers::pi / static_cast<double>(half));
        for (std::size_t block = 0; block < size; block += 2 * half)
        {
            std::complex<double> twiddle = 1.0;
            for (std::size_t offset = 0; offset < half; ++offset)
            {
                const auto even = values[block + offset];
                const auto odd = values[block + offset + half] * twiddle;
                values[block + offset] = even + odd;
                values[block + offset + half] = even - odd;
                twiddle *= step;
            }
        }
    }
}

} // namespace

bool containsNonFinite(const juce::AudioBuffer<float>& buffer)
{
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            if (!std::isfinite(buffer.getSample(channel, sample)))
            {
                return true;
            }
        }
    }
    return false;
}

float maxAbsoluteDifference(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    jassert(sameShape(a, b));

    float difference = 0.0f;
    for (int channel = 0; channel < a.getNumChannels(); ++channel)
    {
        for (int sample = 0; sample < a.getNumSamples(); ++sample)
        {
            const auto sampleDifference =
                std::abs(a.getSample(channel, sample) - b.getSample(channel, sample));
            // std::max would drop a NaN and hide it.
            if (std::isnan(sampleDifference))
            {
                return std::numeric_limits<float>::infinity();
            }
            difference = std::max(difference, sampleDifference);
        }
    }
    return difference;
}

bool bitIdentical(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (!sameShape(a, b))
    {
        return false;
    }

    for (int channel = 0; channel < a.getNumChannels(); ++channel)
    {
        for (int sample = 0; sample < a.getNumSamples(); ++sample)
        {
            if (std::bit_cast<std::uint32_t>(a.getSample(channel, sample)) !=
                std::bit_cast<std::uint32_t>(b.getSample(channel, sample)))
            {
                return false;
            }
        }
    }
    return true;
}

std::vector<float> windowedRms(const juce::AudioBuffer<float>& buffer, int channel,
                               double windowSeconds, double sampleRate)
{
    const auto windowSamples = static_cast<int>(std::lround(windowSeconds * sampleRate));
    if (windowSamples < 1)
    {
        throw std::invalid_argument("RMS window must be at least one sample long");
    }

    const auto numWindows = buffer.getNumSamples() / windowSamples;
    std::vector<float> rms;
    rms.reserve(static_cast<std::size_t>(numWindows));
    for (int window = 0; window < numWindows; ++window)
    {
        const auto sums = sumsOf(buffer, channel, window * windowSamples, windowSamples);
        rms.push_back(static_cast<float>(std::sqrt(sums.squares / windowSamples)));
    }
    return rms;
}

float mean(const juce::AudioBuffer<float>& buffer, int channel)
{
    const auto numSamples = buffer.getNumSamples();
    const auto sums = sumsOf(buffer, channel, 0, numSamples);
    return static_cast<float>(sums.values / numSamples);
}

std::vector<int> findClicks(const juce::AudioBuffer<float>& buffer, int channel, double sampleRate,
                            const ClickDetectorSettings& settings)
{
    const auto rms =
        windowedRms(thirdDifference(buffer, channel), 0, settings.windowSeconds, sampleRate);
    const auto windowSamples = static_cast<int>(std::lround(settings.windowSeconds * sampleRate));
    const auto radius = static_cast<std::size_t>(
        std::lround(settings.contextSeconds / 2.0 / settings.windowSeconds));
    const auto threshold = juce::Decibels::decibelsToGain(settings.thresholdDb);
    // Over silence the median is zero and any sound would stand out. The
    // floor also means a window quieter than it can never be a click. JUCE
    // returns 0 for anything at or below -100 dB unless told otherwise.
    const auto floor = juce::Decibels::decibelsToGain(settings.floorDb, -1000.0f);

    std::vector<int> clicks;
    for (std::size_t window = 0; window < rms.size(); ++window)
    {
        const auto baseline = std::max(medianAround(rms, window, radius), floor);
        if (rms[window] > baseline * threshold)
        {
            clicks.push_back(static_cast<int>(window) * windowSamples);
        }
    }
    return clicks;
}

float rt60Seconds(const juce::AudioBuffer<float>& buffer, int channel, double sampleRate)
{
    constexpr double fitStartDb = -5.0;
    constexpr double fitEndDb = -35.0;

    // Energy left from each sample to the end, built backwards.
    const auto numSamples = static_cast<std::size_t>(buffer.getNumSamples());
    std::vector<double> energyLeft(numSamples + 1, 0.0);
    for (auto sample = numSamples; sample-- > 0;)
    {
        const auto value = static_cast<double>(buffer.getSample(channel, static_cast<int>(sample)));
        if (!std::isfinite(value))
        {
            throw std::invalid_argument("RT60: the channel holds NaN or Inf");
        }
        energyLeft[sample] = energyLeft[sample + 1] + (value * value);
    }
    const auto totalEnergy = energyLeft.front();
    if (totalEnergy <= 0.0)
    {
        throw std::invalid_argument("RT60: the channel is silent");
    }

    // Least-squares line through (time, level in dB) over the fit range.
    double count = 0.0;
    double sumTime = 0.0;
    double sumLevel = 0.0;
    double sumTimeSquared = 0.0;
    double sumTimeLevel = 0.0;
    std::size_t fitStart = numSamples;
    for (std::size_t sample = 0; sample < numSamples; ++sample)
    {
        const auto levelDb = 10.0 * std::log10(energyLeft[sample] / totalEnergy);
        if (levelDb < fitEndDb)
        {
            break;
        }
        if (levelDb <= fitStartDb)
        {
            fitStart = std::min(fitStart, sample);
            const auto time = static_cast<double>(sample) / sampleRate;
            count += 1.0;
            sumTime += time;
            sumLevel += levelDb;
            sumTimeSquared += time * time;
            sumTimeLevel += time * levelDb;
        }
    }
    if (count < 2.0)
    {
        throw std::invalid_argument("RT60: too few samples in the fit range");
    }

    const auto slopeDbPerSecond = ((count * sumTimeLevel) - (sumTime * sumLevel)) /
                                  ((count * sumTimeSquared) - (sumTime * sumTime));
    const auto rt60 = -60.0 / slopeDbPerSecond;

    // The curve always falls to nothing at the end of the render, so it
    // cannot tell a finished tail from a cut one. The render must instead
    // last one measured RT60 after the fit starts: the tail has then fallen
    // about 60 dB, and the energy cut off is too small to bend the fit.
    const auto secondsAfterFitStart = static_cast<double>(numSamples - fitStart) / sampleRate;
    if (!(secondsAfterFitStart >= rt60))
    {
        throw std::invalid_argument("RT60: the render ends before one RT60; render longer");
    }
    return static_cast<float>(rt60);
}

float correlation(const juce::AudioBuffer<float>& buffer, int channelA, int channelB)
{
    const auto numSamples = buffer.getNumSamples();
    const auto a = sumsOf(buffer, channelA, 0, numSamples);
    const auto b = sumsOf(buffer, channelB, 0, numSamples);
    if (!std::isfinite(a.squares) || !std::isfinite(b.squares))
    {
        return std::numeric_limits<float>::infinity();
    }

    double sumProducts = 0.0;
    for (int sample = 0; sample < numSamples; ++sample)
    {
        sumProducts += static_cast<double>(buffer.getSample(channelA, sample)) *
                       static_cast<double>(buffer.getSample(channelB, sample));
    }

    // Covariance and variances, each scaled by the sample count (it cancels).
    const auto count = static_cast<double>(numSamples);
    const auto covariance = sumProducts - (a.values * b.values / count);
    const auto varianceA = a.squares - (a.values * a.values / count);
    const auto varianceB = b.squares - (b.values * b.values / count);
    if (varianceA <= 0.0 || varianceB <= 0.0)
    {
        throw std::invalid_argument("correlation: a channel is constant");
    }
    return static_cast<float>(covariance / std::sqrt(varianceA * varianceB));
}

namespace
{

struct SpectralPeak
{
    double frequencyHz = 0.0;
    double levelDb = 0.0;
};

// The two checks every spectral measurement shares: at least 2 samples (the
// Hann window below divides by numSamples - 1; with one sample a measurement
// could fail only by accident, with a misleading message) and a channel that
// is finite and not silent. `what` names the measurement in the message.
void checkSpectralInput(const juce::AudioBuffer<float>& buffer, int channel, const char* what)
{
    const auto numSamples = buffer.getNumSamples();
    if (numSamples < 2)
    {
        throw std::invalid_argument(std::string(what) + ": the channel needs at least 2 samples");
    }
    const auto sums = sumsOf(buffer, channel, 0, numSamples);
    if (!std::isfinite(sums.squares) || !(sums.squares > 0.0))
    {
        throw std::invalid_argument(std::string(what) + ": the channel is silent or not finite");
    }
}

// Spectrum of one channel weighted by a Hann window, which keeps a strong
// component from leaking far into the rest of the spectrum, and zero-padded
// to a power of two. Zero-padding only interpolates the spectrum: it moves
// neither a peak nor the centroid. Call checkSpectralInput first.
[[nodiscard]] std::vector<std::complex<double>> hannSpectrum(const juce::AudioBuffer<float>& buffer,
                                                             int channel)
{
    const auto numSamples = buffer.getNumSamples();
    std::vector<std::complex<double>> spectrum(std::bit_ceil(static_cast<std::size_t>(numSamples)));
    for (int sample = 0; sample < numSamples; ++sample)
    {
        const auto hann =
            0.5 - (0.5 * std::cos(2.0 * std::numbers::pi * sample / (numSamples - 1)));
        spectrum[static_cast<std::size_t>(sample)] =
            hann * static_cast<double>(buffer.getSample(channel, sample));
    }
    fourierTransform(spectrum);
    return spectrum;
}

// Shared by peakFrequencyHz and peakLevelDb, which document it (Metrics.h).
[[nodiscard]] SpectralPeak strongestPeak(const juce::AudioBuffer<float>& buffer, int channel,
                                         double sampleRate, double minHz, double maxHz)
{
    checkSpectralInput(buffer, channel, "spectral peak");
    const auto numSamples = buffer.getNumSamples();

    // Checked before the casts below: converting NaN, or a value that does not
    // fit, to an integer is undefined behaviour. The negated comparisons also
    // reject NaN, and the order check rejects an infinite or huge minimum.
    if (!(minHz > 0.0) || !(maxHz < sampleRate / 2.0) || !(minHz <= maxHz))
    {
        throw std::invalid_argument("spectral peak: the range must lie in (0, Nyquist)");
    }

    const auto size = std::bit_ceil(static_cast<std::size_t>(numSamples));
    const auto binHz = sampleRate / static_cast<double>(size);
    const auto firstBin = static_cast<std::size_t>(std::ceil(minHz / binHz));
    const auto lastBin = static_cast<std::size_t>(std::floor(maxHz / binHz));
    if (firstBin > lastBin)
    {
        throw std::invalid_argument("spectral peak: the range must hold a bin");
    }

    const auto spectrum = hannSpectrum(buffer, channel);

    const auto power = [&](std::size_t bin) { return std::norm(spectrum[bin]); };
    auto strongestBin = firstBin;
    for (auto bin = firstBin + 1; bin <= lastBin; ++bin)
    {
        if (power(bin) > power(strongestBin))
        {
            strongestBin = bin;
        }
    }

    // Parabola through the dB magnitudes of the strongest bin and its two
    // neighbours (both exist: the range lies strictly inside (0, Nyquist)).
    // Its vertex is kept within half a bin of the strongest one: a neighbour
    // outside the range may be stronger still. A tiny floor keeps the
    // logarithm finite on an exactly empty bin.
    const auto decibels = [&](std::size_t bin) { return 10.0 * std::log10(power(bin) + 1e-300); };
    const auto below = decibels(strongestBin - 1);
    const auto centre = decibels(strongestBin);
    const auto above = decibels(strongestBin + 1);
    const auto curvature = below - (2.0 * centre) + above;
    const auto offset =
        curvature < 0.0 ? std::clamp(0.5 * (below - above) / curvature, -0.5, 0.5) : 0.0;
    const auto vertex =
        centre + (0.5 * (above - below) * offset) + (0.5 * curvature * offset * offset);

    // A full-scale sine gives its peak bin half the sum of the window, and a
    // Hann window sums to (numSamples - 1) / 2.
    const auto fullScale = 20.0 * std::log10((numSamples - 1) / 4.0);
    return {
        .frequencyHz = (static_cast<double>(strongestBin) + offset) * binHz,
        .levelDb = vertex - fullScale,
    };
}

} // namespace

double peakFrequencyHz(const juce::AudioBuffer<float>& buffer, int channel, double sampleRate,
                       double minHz, double maxHz)
{
    return strongestPeak(buffer, channel, sampleRate, minHz, maxHz).frequencyHz;
}

double peakLevelDb(const juce::AudioBuffer<float>& buffer, int channel, double sampleRate,
                   double minHz, double maxHz)
{
    return strongestPeak(buffer, channel, sampleRate, minHz, maxHz).levelDb;
}

double spectralCentroidHz(const juce::AudioBuffer<float>& buffer, int channel, double sampleRate)
{
    checkSpectralInput(buffer, channel, "spectral centroid");
    const auto spectrum = hannSpectrum(buffer, channel);
    const auto binHz = sampleRate / static_cast<double>(spectrum.size());

    // Bins 0 to Nyquist: the upper half of the spectrum of a real signal
    // mirrors the lower half.
    double weightedSum = 0.0;
    double totalPower = 0.0;
    for (std::size_t bin = 0; bin <= spectrum.size() / 2; ++bin)
    {
        const auto power = std::norm(spectrum[bin]);
        weightedSum += static_cast<double>(bin) * binHz * power;
        totalPower += power;
    }
    return weightedSum / totalPower;
}

} // namespace costalejana::render
