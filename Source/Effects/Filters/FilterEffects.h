#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace coresynth::effects::filters
{
// All instances are stereo, in-place and owned by one thread. Prepare,
// configuration, reset and process must be serialized by the caller.
// Rates: [8000, 384000] Hz; frequencies: [10, 0.49 * sample rate] Hz;
// Q: [0.1, 10]; EQ gain: [-24, 24] dB. Invalid calls leave the
// configuration, rate and state unchanged. Configure only after prepare.
// Successful prepare and explicit reset clear all state. Parameter changes
// retain each section's input/output history. There is no smoothing or
// interpolation, so automation can click and rapid changes need smoothing
// by the caller.
// Buffers must be separate, non-overlapping arrays of count floats.
// Non-finite input is replaced by zero and output is limited to float range.
// Processing, configuration and preparation do not allocate or lock.
namespace detail
{
constexpr double pi = 3.14159265358979323846264338327950288;

inline bool validRate(double rate) noexcept
{
    return std::isfinite(rate) && rate >= 8000.0 && rate <= 384000.0;
}

inline bool validFrequency(double frequency, double rate) noexcept
{
    return std::isfinite(frequency) && frequency >= 10.0 && frequency <= rate * 0.49;
}

inline bool validQ(double q) noexcept
{
    return std::isfinite(q) && q >= 0.1 && q <= 10.0;
}

inline bool validGain(double gain) noexcept
{
    return std::isfinite(gain) && gain >= -24.0 && gain <= 24.0;
}

struct Coefficients
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

struct Section
{
    Coefficients coefficients;
    struct History { double x1 = 0, x2 = 0, y1 = 0, y2 = 0; };
    std::array<History, 2> history {};

    void reset() noexcept { history = {}; }

    double process(double input, std::size_t channel) noexcept
    {
        auto& h = history[channel];
        const auto& c = coefficients;
        double output = c.b0 * input + c.b1 * h.x1 + c.b2 * h.x2
                        - c.a1 * h.y1 - c.a2 * h.y2;
        constexpr double limit = std::numeric_limits<float>::max();
        if (!std::isfinite(output))
            output = 0.0;
        output = std::clamp(output, -limit, limit);
        h.x2 = h.x1; h.x1 = input;
        h.y2 = h.y1; h.y1 = output;
        return output;
    }
};

enum class Type { lowPass, highPass, bandPass, notch, peak };

inline Coefficients peak(double cosine, double sine, double q, double gainDb) noexcept
{
    if (gainDb == 0.0)
        return {};
    const double alpha = sine / (2.0 * q);
    const double a = std::pow(10.0, gainDb / 40.0);
    const double b0 = 1 + alpha * a, b1 = -2 * cosine, b2 = 1 - alpha * a;
    const double a0 = 1 + alpha / a, a1 = -2 * cosine, a2 = 1 - alpha / a;
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

// RBJ cookbook biquads, with a constant-peak-gain band-pass.
inline Coefficients design(Type type, double rate, double frequency, double q,
                           double gainDb = 0.0) noexcept
{
    if (type == Type::peak && gainDb == 0.0)
        return {};
    const double omega = 2.0 * pi * frequency / rate;
    const double cosine = std::cos(omega);
    const double sine = std::sin(omega);
    if (type == Type::peak)
        return peak(cosine, sine, q, gainDb);
    const double alpha = sine / (2.0 * q);
    double b0 = 0, b1 = 0, b2 = 0, a0 = 1 + alpha;
    double a1 = -2 * cosine, a2 = 1 - alpha;
    switch (type)
    {
        case Type::lowPass:
            b0 = (1 - cosine) / 2; b1 = 1 - cosine; b2 = b0;
            break;
        case Type::highPass:
            b0 = (1 + cosine) / 2; b1 = -(1 + cosine); b2 = b0;
            break;
        case Type::bandPass:
            b0 = alpha; b1 = 0; b2 = -alpha;
            break;
        case Type::notch:
            b0 = 1; b1 = -2 * cosine; b2 = 1;
            break;
        case Type::peak: break;
    }
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

template <std::size_t N>
inline bool process(std::array<Section, N>& sections, bool prepared,
                    float* left, float* right, std::size_t count) noexcept
{
    if (!prepared || (count != 0 && (!left || !right || left == right)))
        return false;
    for (std::size_t i = 0; i < count; ++i)
    {
        double l = std::isfinite(left[i]) ? left[i] : 0.0;
        double r = std::isfinite(right[i]) ? right[i] : 0.0;
        for (auto& section : sections)
        {
            l = section.process(l, 0);
            r = section.process(r, 1);
        }
        left[i] = static_cast<float>(l);
        right[i] = static_cast<float>(r);
    }
    return true;
}
} // namespace detail

struct FilterParameters
{
    double frequencyHz = 1000.0;
    double q = 0.7071067811865476;
};

template <detail::Type Kind>
class Filter
{
public:
    bool prepare(double sampleRate) noexcept
    {
        if (!detail::validRate(sampleRate)
            || !detail::validFrequency(parameters.frequencyHz, sampleRate))
            return false;
        rate = sampleRate;
        prepared = true;
        sections[0].coefficients = detail::design(Kind, rate, parameters.frequencyHz, parameters.q);
        reset();
        return true;
    }

    bool setParameters(FilterParameters value) noexcept
    {
        if (!prepared || !detail::validFrequency(value.frequencyHz, rate) || !detail::validQ(value.q))
            return false;
        if (value.frequencyHz == parameters.frequencyHz && value.q == parameters.q)
            return true;
        parameters = value;
        sections[0].coefficients = detail::design(Kind, rate, value.frequencyHz, value.q);
        return true;
    }

    FilterParameters getParameters() const noexcept { return parameters; }
    bool isPrepared() const noexcept { return prepared; }
    void reset() noexcept { sections[0].reset(); }
    bool process(float* left, float* right, std::size_t count) noexcept
    {
        return detail::process(sections, prepared, left, right, count);
    }

private:
    FilterParameters parameters {};
    std::array<detail::Section, 1> sections {};
    double rate = 0;
    bool prepared = false;
};

using LowPassFilter = Filter<detail::Type::lowPass>;
using HighPassFilter = Filter<detail::Type::highPass>;
using BandPassFilter = Filter<detail::Type::bandPass>;
using NotchFilter = Filter<detail::Type::notch>;

struct EQBand
{
    double frequencyHz = 1000.0;
    double q = 1.0;
    double gainDb = 0.0;
};

// N cascaded independently tunable peaking bands.
template <std::size_t N>
class PeakingEQ
{
public:
    static constexpr std::size_t bandCount = N;

    explicit PeakingEQ(const std::array<EQBand, N>& defaults) noexcept : bands(defaults) {}

    bool prepare(double sampleRate) noexcept
    {
        if (!detail::validRate(sampleRate))
            return false;
        for (const auto& band : bands)
            if (!detail::validFrequency(band.frequencyHz, sampleRate)
                || !detail::validQ(band.q) || !detail::validGain(band.gainDb))
                return false;
        rate = sampleRate;
        prepared = true;
        trigValid.fill(false);
        for (std::size_t i = 0; i < N; ++i)
            updateCoefficients(i);
        reset();
        return true;
    }

    bool setBand(std::size_t index, EQBand value) noexcept
    {
        if (!prepared || index >= N || !detail::validFrequency(value.frequencyHz, rate)
            || !detail::validQ(value.q) || !detail::validGain(value.gainDb))
            return false;
        if (value.frequencyHz == bands[index].frequencyHz && value.q == bands[index].q
            && value.gainDb == bands[index].gainDb)
            return true;
        if (value.frequencyHz != bands[index].frequencyHz)
            trigValid[index] = false;
        bands[index] = value;
        updateCoefficients(index);
        return true;
    }

    const EQBand* getBand(std::size_t index) const noexcept
    {
        return index < N ? &bands[index] : nullptr;
    }
    bool isPrepared() const noexcept { return prepared; }
    void reset() noexcept { for (auto& section : sections) section.reset(); }
    bool process(float* left, float* right, std::size_t count) noexcept
    {
        return detail::process(sections, prepared, left, right, count);
    }

private:
    void updateCoefficients(std::size_t index) noexcept
    {
        const auto& band = bands[index];
        if (band.gainDb == 0.0)
        {
            sections[index].coefficients = {};
            return;
        }
        if (!trigValid[index])
        {
            const double omega = 2.0 * detail::pi * band.frequencyHz / rate;
            cosines[index] = std::cos(omega);
            sines[index] = std::sin(omega);
            trigValid[index] = true;
        }
        sections[index].coefficients = detail::peak(cosines[index], sines[index], band.q, band.gainDb);
    }

    std::array<EQBand, N> bands;
    std::array<detail::Section, N> sections {};
    std::array<double, N> cosines {}, sines {};
    std::array<bool, N> trigValid {};
    double rate = 0;
    bool prepared = false;
};

// Three fully parametric peaking bands, each with frequency, Q and gain.
class ParametricEQ : public PeakingEQ<3>
{
public:
    ParametricEQ() noexcept : PeakingEQ({{{200, 1, 0}, {1000, 1, 0}, {3000, 1, 0}}}) {}
};

// Five independent fixed-Q sliders. Their centre frequencies are adjustable;
// bands need not be sorted or uniformly spaced. Q is fixed at 1.4.
class GraphicEQ
{
public:
    static constexpr std::size_t bandCount = 5;
    static constexpr double bandQ = 1.4;

    GraphicEQ() noexcept : eq({{{100, bandQ, 0}, {250, bandQ, 0},
                                 {500, bandQ, 0}, {1000, bandQ, 0},
                                 {2000, bandQ, 0}}}) {}
    bool prepare(double rate) noexcept { return eq.prepare(rate); }
    bool setBand(std::size_t index, double frequencyHz, double gainDb) noexcept
    {
        return eq.setBand(index, {frequencyHz, bandQ, gainDb});
    }
    const EQBand* getBand(std::size_t index) const noexcept { return eq.getBand(index); }
    bool isPrepared() const noexcept { return eq.isPrepared(); }
    void reset() noexcept { eq.reset(); }
    bool process(float* left, float* right, std::size_t count) noexcept
    {
        return eq.process(left, right, count);
    }

private:
    PeakingEQ<bandCount> eq;
};
} // namespace coresynth::effects::filters
