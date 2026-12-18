#include "Allpass.h"

#include <cassert>
#include <cmath>

namespace costalejana::dsp
{

void Allpass::prepare(std::size_t delaySamples)
{
    line.prepare(delaySamples);
}

void Allpass::reset() noexcept
{
    line.reset();
}

float Allpass::process(float input, float gain) noexcept
{
    assert(std::abs(gain) < 1.0f);
    // One delay shared by both paths (the canonical form):
    //   v[n] = x[n] + g * v[n - D]
    //   y[n] = v[n - D] - g * v[n]
    const auto delayed = line.read(line.maximumDelay());
    const auto stored = input + (gain * delayed);
    line.write(stored);
    return delayed - (gain * stored);
}

} // namespace costalejana::dsp
