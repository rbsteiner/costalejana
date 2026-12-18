#include "PreDiffuser.h"

#include <cmath>

namespace costalejana::dsp
{

void PreDiffuser::prepare(const std::array<std::size_t, stageCount>& delaySamples)
{
    for (std::size_t stage = 0; stage < stageCount; ++stage)
    {
        stages[stage].prepare(delaySamples[stage]);
    }
    prepared = true;
}

void PreDiffuser::reset() noexcept
{
    for (auto& stage : stages)
    {
        stage.reset();
    }
}

bool PreDiffuser::isPrepared() const noexcept
{
    return prepared;
}

float PreDiffuser::process(float input, float gain) noexcept
{
    auto signal = std::isfinite(input) ? input : 0.0f;
    for (auto& stage : stages)
    {
        signal = stage.process(signal, gain);
    }
    return signal;
}

} // namespace costalejana::dsp
