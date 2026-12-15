#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace coresynth::effects::distortion
{
namespace detail
{
inline bool inRange(double value, double minimum, double maximum) noexcept
{
    return std::isfinite(value) && value >= minimum && value <= maximum;
}

inline double clean(float value) noexcept
{
    return std::isfinite(value) ? static_cast<double>(value) : 0.0;
}

inline float output(double dry, double wet, double mix) noexcept
{
    constexpr double limit = std::numeric_limits<float>::max();
    return static_cast<float>(std::clamp((1.0 - mix) * dry + mix * wet, -limit, limit));
}

inline bool separateBuffers(const float* left, const float* right, std::size_t count) noexcept
{
    if (count == 0)
        return true;
    if (!left || !right || count > std::numeric_limits<std::uintptr_t>::max() / sizeof(float))
        return false;
    const auto a = reinterpret_cast<std::uintptr_t>(left);
    const auto b = reinterpret_cast<std::uintptr_t>(right);
    const auto bytes = static_cast<std::uintptr_t>(count * sizeof(float));
    return a <= b ? b - a >= bytes : a - b >= bytes;
}

template <typename Derived, typename Parameters>
class StereoEffect
{
public:
    bool prepare(double sampleRate) noexcept
    {
        if (!inRange(sampleRate, 8000.0, 384000.0))
            return false;
        rate = sampleRate;
        prepared = true;
        self().update();
        reset();
        return true;
    }

    bool setParameters(const Parameters& value) noexcept
    {
        if (!value.valid())
            return false;
        parameters = value;
        self().update();
        return true;
    }

    Parameters getParameters() const noexcept { return parameters; }
    bool isPrepared() const noexcept { return prepared; }
    void reset() noexcept { self().clear(); }

    bool processSample(float& left, float& right) noexcept
    {
        if (!prepared || &left == &right)
            return false;
        const double l = clean(left), r = clean(right);
        double wetLeft = 0.0, wetRight = 0.0;
        self().tick(l, r, wetLeft, wetRight);
        left = output(l, wetLeft, parameters.mix);
        right = output(r, wetRight, parameters.mix);
        return true;
    }

    bool process(float* left, float* right, std::size_t count) noexcept
    {
        if (!prepared || !separateBuffers(left, right, count))
            return false;
        for (std::size_t i = 0; i < count; ++i)
            processSample(left[i], right[i]);
        return true;
    }

protected:
    Parameters parameters {};
    double rate = 48000.0;

private:
    Derived& self() noexcept { return static_cast<Derived&>(*this); }
    bool prepared = false;
};
}

struct TubeDriveParameters
{
    double drive = 2.0; // linear input gain
    double bias = 0.2;
    double mix = 1.0;
    bool valid() const noexcept
    {
        return detail::inRange(drive, 1.0, 20.0) && detail::inRange(bias, -0.75, 0.75)
            && detail::inRange(mix, 0.0, 1.0);
    }
};

class TubeDrive : public detail::StereoEffect<TubeDrive, TubeDriveParameters>
{
    friend class detail::StereoEffect<TubeDrive, TubeDriveParameters>;
    void update() noexcept { offset = std::tanh(parameters.bias); }
    void clear() noexcept {}
    void tick(double l, double r, double& outL, double& outR) noexcept
    {
        const auto shape = [this](double x) {
            return std::tanh(parameters.drive * x + parameters.bias) - offset;
        };
        outL = shape(l);
        outR = shape(r);
    }
    double offset = std::tanh(0.2);
};

struct TapeSaturationParameters
{
    double drive = 2.0;
    double warmth = 0.5;
    double mix = 1.0;
    bool valid() const noexcept
    {
        return detail::inRange(drive, 1.0, 12.0) && detail::inRange(warmth, 0.0, 1.0)
            && detail::inRange(mix, 0.0, 1.0);
    }
};

class TapeSaturation : public detail::StereoEffect<TapeSaturation, TapeSaturationParameters>
{
    friend class detail::StereoEffect<TapeSaturation, TapeSaturationParameters>;
    void update() noexcept
    {
        // The slow component adds level-dependent low-frequency saturation.
        coefficient = 1.0 - std::exp(-2.0 * 3.14159265358979323846 * 180.0 / rate);
    }
    void clear() noexcept { low[0] = low[1] = 0.0; }
    double channel(double x, int index) noexcept
    {
        low[index] += coefficient * (x - low[index]);
        if (std::abs(low[index]) < 1.0e-30)
            low[index] = 0.0;
        return std::tanh(parameters.drive * (x + parameters.warmth * low[index]));
    }
    void tick(double l, double r, double& outL, double& outR) noexcept
    {
        outL = channel(l, 0);
        outR = channel(r, 1);
    }
    double low[2] {};
    double coefficient = 0.0;
};

struct AnalogDistortionParameters
{
    double drive = 4.0;
    double toneHz = 3000.0;
    double mix = 1.0;
    bool valid() const noexcept
    {
        return detail::inRange(drive, 1.0, 30.0) && detail::inRange(toneHz, 100.0, 3500.0)
            && detail::inRange(mix, 0.0, 1.0);
    }
};

class AnalogDistortion : public detail::StereoEffect<AnalogDistortion, AnalogDistortionParameters>
{
    friend class detail::StereoEffect<AnalogDistortion, AnalogDistortionParameters>;
    void update() noexcept
    {
        coefficient = 1.0 - std::exp(-2.0 * 3.14159265358979323846 * parameters.toneHz / rate);
    }
    void clear() noexcept { state[0] = state[1] = 0.0; }
    double channel(double x, int index) noexcept
    {
        const double clipped = std::clamp(parameters.drive * x, -1.0, 1.0);
        state[index] += coefficient * (clipped - state[index]);
        if (std::abs(state[index]) < 1.0e-30)
            state[index] = 0.0;
        return state[index];
    }
    void tick(double l, double r, double& outL, double& outR) noexcept
    {
        outL = channel(l, 0);
        outR = channel(r, 1);
    }
    double state[2] {};
    double coefficient = 0.0;
};

struct BitCrusherParameters
{
    int bits = 8;
    int holdSamples = 4;
    double mix = 1.0;
    bool valid() const noexcept
    {
        return bits >= 2 && bits <= 16 && holdSamples >= 1 && holdSamples <= 64
            && detail::inRange(mix, 0.0, 1.0);
    }
};

class BitCrusher : public detail::StereoEffect<BitCrusher, BitCrusherParameters>
{
    friend class detail::StereoEffect<BitCrusher, BitCrusherParameters>;
    void update() noexcept { levels = (1 << (parameters.bits - 1)) - 1; }
    void clear() noexcept { remaining = 0; held[0] = held[1] = 0.0; }
    void tick(double l, double r, double& outL, double& outR) noexcept
    {
        if (remaining == 0)
        {
            held[0] = std::round(std::clamp(l, -1.0, 1.0) * levels) / levels;
            held[1] = std::round(std::clamp(r, -1.0, 1.0) * levels) / levels;
            remaining = parameters.holdSamples;
        }
        outL = held[0];
        outR = held[1];
        --remaining;
    }
    double held[2] {};
    int levels = 127;
    int remaining = 0;
};

struct WavefolderParameters
{
    double drive = 3.0;
    double mix = 1.0;
    bool valid() const noexcept
    {
        return detail::inRange(drive, 1.0, 20.0) && detail::inRange(mix, 0.0, 1.0);
    }
};

class Wavefolder : public detail::StereoEffect<Wavefolder, WavefolderParameters>
{
    friend class detail::StereoEffect<Wavefolder, WavefolderParameters>;
    void update() noexcept {}
    void clear() noexcept {}
    static double fold(double x) noexcept
    {
        double phase = std::fmod(x + 1.0, 4.0);
        if (phase < 0.0)
            phase += 4.0;
        return phase <= 2.0 ? phase - 1.0 : 3.0 - phase;
    }
    void tick(double l, double r, double& outL, double& outR) noexcept
    {
        outL = fold(parameters.drive * l);
        outR = fold(parameters.drive * r);
    }
};
}
