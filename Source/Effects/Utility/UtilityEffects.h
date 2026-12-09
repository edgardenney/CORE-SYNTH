#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace coresynth::effects
{
class GainUtility
{
public:
    // Reject invalid settings without changing the last accepted gain.
    bool setGainDb(float db) noexcept
    {
        if (!std::isfinite(db) || db < -60.0f || db > 24.0f)
            return false;
        gain = std::pow(10.0, static_cast<double>(db) / 20.0);
        return true;
    }

    void processSample(float& left, float& right) const noexcept
    {
        left = scale(left);
        right = scale(right);
    }

private:
    float scale(float value) const noexcept
    {
        constexpr double limit = std::numeric_limits<float>::max();
        return std::isfinite(value)
            ? static_cast<float>(std::clamp(static_cast<double>(value) * gain, -limit, limit))
            : 0.0f;
    }

    double gain = 1.0;
};

class DcOffsetRemover
{
public:
    bool prepare(double sampleRate, double cutoffHz) noexcept
    {
        if (!std::isfinite(sampleRate) || !std::isfinite(cutoffHz)
            || sampleRate <= 0.0 || sampleRate > 384000.0
            || cutoffHz < 1.0 || cutoffHz > 30.0)
            return false;
        rate = sampleRate;
        setCutoffHz(cutoffHz);
        prepared = true;
        reset();
        return true;
    }

    bool setCutoffHz(double cutoffHz) noexcept
    {
        if (rate <= 0.0 || !std::isfinite(cutoffHz) || cutoffHz < 1.0 || cutoffHz > 30.0)
            return false;
        coefficient = std::exp(-2.0 * 3.14159265358979323846 * cutoffHz / rate);
        return true;
    }

    void reset() noexcept
    {
        previousInput[0] = previousInput[1] = 0.0;
        previousOutput[0] = previousOutput[1] = 0.0;
    }

    bool processSample(float& left, float& right) noexcept
    {
        if (!prepared)
            return false;
        left = processChannel(left, 0);
        right = processChannel(right, 1);
        return true;
    }

private:
    float processChannel(float input, unsigned channel) noexcept
    {
        const double x = std::isfinite(input) ? static_cast<double>(input) : 0.0;
        const double output = x - previousInput[channel] + coefficient * previousOutput[channel];
        previousInput[channel] = x;
        previousOutput[channel] = std::abs(output) < 1.0e-30 ? 0.0 : output;
        constexpr double limit = std::numeric_limits<float>::max();
        return static_cast<float>(std::clamp(output, -limit, limit));
    }

    bool prepared = false;
    double rate = 0.0;
    double coefficient = 0.0;
    double previousInput[2] {};
    double previousOutput[2] {};
};
}
