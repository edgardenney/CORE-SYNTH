#include "FMOperator.h"
#include <algorithm>
#include <cmath>

namespace core::fm
{
namespace
{
constexpr double twoPi = 6.283185307179586476925286766559;
constexpr int oversampling = 4;
}

void Operator::reset(double carrier, double modulator) noexcept
{
    carrierPhase = std::isfinite(carrier) ? carrier - std::floor(carrier) : 0.0;
    modulatorPhase = std::isfinite(modulator) ? modulator - std::floor(modulator) : 0.0;
    previousModulator = 0.0;
}

float Operator::nextSample(double carrierHz, double sampleRate,
                           const Parameters& input) noexcept
{
    if (!std::isfinite(carrierHz) || !std::isfinite(sampleRate)
        || carrierHz <= 0.0 || sampleRate < 8000.0 || sampleRate > 384000.0
        || carrierHz >= sampleRate * 0.5)
        return 0.0f;

    const auto ratio = std::isfinite(input.ratio)
        ? std::clamp(input.ratio, 0.25, 16.0) : 1.0;
    const auto index = std::isfinite(input.index)
        ? std::clamp(input.index, 0.0, 12.0) : 0.0;
    const auto feedback = std::isfinite(input.feedback)
        ? std::clamp(input.feedback, 0.0, 0.95) : 0.0;

    const double carrierStep = carrierHz / (sampleRate * oversampling);
    const double modulatorStep = carrierStep * ratio;
    double sum = 0.0;
    for (int i = 0; i < oversampling; ++i)
    {
        const double modulator = std::sin(twoPi * modulatorPhase
                                          + feedback * previousModulator);
        previousModulator = modulator;
        sum += std::sin(twoPi * carrierPhase + index * modulator);
        carrierPhase += carrierStep;
        modulatorPhase += modulatorStep;
        if (carrierPhase >= 1.0) carrierPhase -= std::floor(carrierPhase);
        if (modulatorPhase >= 1.0) modulatorPhase -= std::floor(modulatorPhase);
    }
    const auto result = static_cast<float>(sum / oversampling);
    return std::isfinite(result) ? result : 0.0f;
}
}
