#include "PhaseDistortion.h"
#include <algorithm>
#include <cmath>

namespace core::pd
{
float Oscillator::nextSample(double phase, double phaseIncrement, double shape) noexcept
{
    if (!std::isfinite(phase) || !std::isfinite(phaseIncrement)
        || !std::isfinite(shape) || phaseIncrement <= 0.0
        || phaseIncrement >= 0.5)
        return 0.0f;

    constexpr double twoPi = 6.283185307179586476925286766559;
    constexpr int oversampling = 4;
    const double breakpoint = std::clamp(shape, 0.05, 0.95);
    double sum = 0.0;
    for (int i = 0; i < oversampling; ++i)
    {
        double p = phase + phaseIncrement * (static_cast<double>(i) / oversampling);
        p -= std::floor(p);
        const double warped = p < breakpoint
            ? 0.5 * p / breakpoint
            : 0.5 + 0.5 * (p - breakpoint) / (1.0 - breakpoint);
        sum += std::sin(twoPi * warped);
    }
    const auto result = static_cast<float>(sum / oversampling);
    return std::isfinite(result) ? result : 0.0f;
}
}
