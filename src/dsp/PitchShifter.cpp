#include "PitchShifter.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>

namespace costalejana::dsp
{

namespace
{

// Below this energy a stretch of input counts as silence: its correlation
// means nothing, so it never wins a search.
constexpr double silentEnergy = 1e-20;

} // namespace

void PitchShifter::prepare(float maximumGrainSamples, float maximumRatio,
                           std::size_t maximumExtraSamples, std::size_t comparedSamples)
{
    assert(maximumGrainSamples >= minimumGrainSamples && maximumRatio >= 1.0f &&
           comparedSamples >= 1);
    searchSamples = maximumExtraSamples;
    correlationSamples = comparedSamples;

    const auto longestSpan =
        static_cast<std::size_t>(std::ceil((maximumRatio - 1.0f) * maximumGrainSamples));
    const auto longestHalfGrain = static_cast<std::size_t>(std::ceil(maximumGrainSamples / 2.0f));
    // A tap reads down to 1 + span + the largest extra delay (search + 1),
    // plus the sample after it for the interpolation.
    const auto tapReach = longestSpan + searchSamples + 4;
    // A search reads its compared stretch at the largest lag (half the span
    // plus the search), for up to half a grain after it started.
    const auto searchReach =
        correlationSamples + ((longestSpan + 1) / 2) + searchSamples + longestHalfGrain + 2;
    delayLine.prepare(std::max(tapReach, searchReach));
    reset();
}

void PitchShifter::reset() noexcept
{
    delayLine.reset();
    phase = 0.0f;
    extraDelay.fill(0.0f);
    searches.fill(Search{});
}

float PitchShifter::process(float input, float ratio, float grainSamples) noexcept
{
    assert(ratio >= 1.0f && grainSamples >= minimumGrainSamples);
    // Written first, so that delay 1 is this very input.
    delayLine.write(input);

    // Each tap's delay falls by `span` over a grain, that is by (ratio - 1)
    // samples per sample: it reads `ratio` samples for every one written.
    const auto span = (ratio - 1.0f) * grainSamples;
    const auto tapPhases = std::array{phase, phase < 0.5f ? phase + 0.5f : phase - 0.5f};
    std::array<float, tapCount> taps{};
    for (std::size_t tap = 0; tap < tapCount; ++tap)
    {
        taps[tap] =
            delayLine.readInterpolated(1.0f + extraDelay[tap] + (span * (1.0f - tapPhases[tap])));
    }

    // Hann window sin^2(pi x phase). Half a grain later it is cos^2, so the
    // second tap's window is exactly 1 minus the first one's: the sum is 1
    // without rounding drift, and the output never exceeds the input peak.
    const auto sine = std::sin(std::numbers::pi_v<float> * phase);
    const auto firstWeight = sine * sine;
    const auto output = (firstWeight * taps[0]) + ((1.0f - firstWeight) * taps[1]);

    for (auto& search : searches)
    {
        advanceSearch(search);
    }

    // A tap restarts when its phase wraps: the first one at 1, the second at
    // 0.5. It takes the extra delay its search found, and the other tap,
    // which now starts the second half of its grain, starts searching for
    // its own restart, half a grain away.
    const auto previousPhase = phase;
    phase += 1.0f / grainSamples;
    const auto restart = [&](std::size_t tap)
    {
        auto& search = searches[tap];
        extraDelay[tap] = search.active ? extraDelayFrom(search) : 0.0f;
        search.active = false;
        const auto searchingTap = 1 - tap;
        startSearch(searches[searchingTap], ratio, grainSamples, extraDelay[tap]);
    };
    if (previousPhase < 0.5f && phase >= 0.5f)
    {
        restart(1);
    }
    if (phase >= 1.0f)
    {
        phase -= 1.0f;
        restart(0);
    }
    return output;
}

void PitchShifter::startSearch(Search& search, float ratio, float grainSamples,
                               float restartedTapExtraDelay) const noexcept
{
    // The search is for the tap that restarts half a grain from now. By then
    // the tap that has just restarted sits halfway through its grain, at
    // delay 1 + restartedTapExtraDelay + span / 2, and the searching one
    // starts at 1 + extra + span. With no extra delay they are span / 2 -
    // restartedTapExtraDelay apart: the base lag. Whole lags from there up to
    // the search length are tried, never below 0 (a lag below 0 would compare
    // with input not yet written).
    const auto span = (ratio - 1.0f) * grainSamples;
    search = Search{};
    search.active = true;
    search.baseLag = (span / 2.0f) - restartedTapExtraDelay;
    const auto lowestWholeLag = static_cast<std::int64_t>(std::ceil(search.baseLag));
    search.firstLag = static_cast<std::size_t>(std::max<std::int64_t>(0, lowestWholeLag));
    search.lastLag = std::max(search.firstLag,
                              static_cast<std::size_t>(std::max<std::int64_t>(
                                  0, lowestWholeLag + static_cast<std::int64_t>(searchSamples))));
    // Enough lags per sample to finish within the half grain before the
    // restart: 1 at the indicative 80 ms grain and 15 ms search.
    const auto lagCount = static_cast<float>(search.lastLag - search.firstLag + 1);
    search.lagsPerSample = std::max<std::size_t>(
        1, static_cast<std::size_t>(std::ceil(lagCount / (grainSamples / 2.0f))));
    search.nextLag = search.firstLag;
    search.bestLag = search.firstLag;
    search.bestScore = std::numeric_limits<double>::lowest();
}

void PitchShifter::advanceSearch(Search& search) const noexcept
{
    if (!search.active || search.nextLag > search.lastLag)
    {
        return;
    }
    ++search.elapsed;
    const auto length = correlationSamples;

    if (search.nextLag == search.firstLag)
    {
        // The reference is the most recent stretch when the search started;
        // the first candidate's energy is summed in full, the next ones
        // slide by one sample.
        for (std::size_t delay = 1; delay <= length; ++delay)
        {
            const auto reference = static_cast<double>(atSearchStart(search, delay));
            const auto candidate =
                static_cast<double>(atSearchStart(search, delay + search.firstLag));
            search.referenceEnergy += reference * reference;
            search.candidateEnergy += candidate * candidate;
        }
    }

    for (std::size_t step = 0; step < search.lagsPerSample && search.nextLag <= search.lastLag;
         ++step)
    {
        const auto lag = search.nextLag;
        if (search.referenceEnergy > silentEnergy && search.candidateEnergy > silentEnergy)
        {
            double product = 0.0;
            for (std::size_t delay = 1; delay <= length; ++delay)
            {
                product += static_cast<double>(atSearchStart(search, delay)) *
                           static_cast<double>(atSearchStart(search, delay + lag));
            }
            // The squared normalised correlation, keeping its sign; the
            // reference energy is the same for every lag, so it is left out.
            // A strict comparison keeps the lowest lag on a tie (a constant).
            const auto score = product * std::abs(product) / search.candidateEnergy;
            if (score > search.bestScore)
            {
                search.bestScore = score;
                search.bestLag = lag;
            }
        }
        // Slide the candidate energy to the next lag: its newest sample
        // leaves, the one after its oldest arrives.
        const auto leaving = static_cast<double>(atSearchStart(search, 1 + lag));
        const auto arriving = static_cast<double>(atSearchStart(search, length + lag + 1));
        search.candidateEnergy += (arriving * arriving) - (leaving * leaving);
        search.nextLag = lag + 1;
    }
}

float PitchShifter::extraDelayFrom(const Search& search) const noexcept
{
    const auto extra = static_cast<float>(search.bestLag) - search.baseLag;
    assert(extra >= 0.0f && extra <= static_cast<float>(searchSamples) + 1.0f);
    return extra;
}

float PitchShifter::atSearchStart(const Search& search, std::size_t delay) const noexcept
{
    return delayLine.read(delay + search.elapsed);
}

} // namespace costalejana::dsp
