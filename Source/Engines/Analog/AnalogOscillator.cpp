#include "AnalogOscillator.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float twoPi = 6.28318530717958647692f;

float polyBlep(float phase, float increment)
{
    if (increment <= 0.0f)
        return 0.0f;
    if (phase < increment)
    {
        const auto t = phase / increment;
        return t + t - t * t - 1.0f;
    }
    if (phase > 1.0f - increment)
    {
        const auto t = (phase - 1.0f) / increment;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}
}

namespace coresynth::analog
{
float renderWaveform(int type, float phase, float phaseIncrement, float pulseWidth)
{
    const auto theta = twoPi * phase;
    switch (type)
    {
        case 0:
            return std::sin(theta);
        case 1:
            return 2.0f * phase - 1.0f - polyBlep(phase, phaseIncrement);
        case 2:
        {
            const auto minimumWidth = std::min(0.5f, phaseIncrement);
            const auto width = std::clamp(pulseWidth, minimumWidth, 1.0f - minimumWidth);
            const auto fallingEdge = std::fmod(phase + 1.0f - width, 1.0f);
            return (phase < width ? 1.0f : -1.0f)
                 + polyBlep(phase, phaseIncrement)
                 - polyBlep(fallingEdge, phaseIncrement);
        }
        case 3:
            return 2.0f * std::abs(2.0f * phase - 1.0f) - 1.0f;
        default:
            return 2.0f * std::abs(2.0f * phase - 1.0f) - 1.0f;
    }
}
}
