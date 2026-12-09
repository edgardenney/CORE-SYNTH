#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <vector>

namespace coresynth::effects::modulation
{
// Standalone stereo DSP; no host, tempo, UI or rack integration.
// One owning thread must serialize every call. Parameters change immediately,
// preserving phase/history; callers must ramp/crossfade automation to avoid clicks.
// Failed prepare/setParameters/process calls preserve state and audio. Successful
// prepare and reset clear history and restart phase. Set parameters after prepare.
// prepare alone may allocate (delay effects only); all other calls allocate/lock
// nothing. Non-finite input becomes zero. Dry signals retain the full float
// range; delayed wet paths, feedback and all-pass states are limited to +/-32.
// Outputs saturate to finite float range. See README.md for limitations.
namespace detail
{
constexpr double pi = 3.1415926535897932384626433832795;

inline bool within(double value, double minimum, double maximum) noexcept
{
    return std::isfinite(value) && value >= minimum && value <= maximum;
}

inline double bounded(double value) noexcept
{
    return std::isfinite(value) ? std::clamp(value, -32.0, 32.0) : 0.0;
}

inline float outputSample(double value) noexcept
{
    constexpr double limit = std::numeric_limits<float>::max();
    return std::isfinite(value) ? static_cast<float>(std::clamp(value, -limit, limit)) : 0.0f;
}

inline double blend(double dry, double wet, double mix) noexcept
{
    // Keep endpoint transparency (including signed zero) and avoid subtracting
    // a float-range dry signal only to add it back at the fully wet endpoint.
    if (mix == 0.0)
        return dry;
    if (mix == 1.0)
        return wet;
    return (1.0 - mix) * dry + mix * wet;
}

inline bool stereoBuffers(float* left, float* right, std::size_t count) noexcept
{
    if (count == 0)
        return true;
    if (left == nullptr || right == nullptr)
        return false;
    const auto a = reinterpret_cast<std::uintptr_t>(left);
    const auto b = reinterpret_cast<std::uintptr_t>(right);
    return count <= (a > b ? a - b : b - a) / sizeof(float);
}

class StereoDelay
{
public:
    StereoDelay() = default;
    StereoDelay(const StereoDelay&) = delete;
    StereoDelay& operator=(const StereoDelay&) = delete;

    bool prepare(double rate, double maximumSeconds) noexcept
    {
        try
        {
            std::array<std::vector<double>, 2> replacement;
            const auto size = static_cast<std::size_t>(std::ceil(rate * maximumSeconds)) + 4;
            for (auto& channel : replacement)
                channel.resize(size, 0.0);
            data.swap(replacement);
            writeIndex = 0;
            return true;
        }
        catch (const std::bad_alloc&)
        {
            return false;
        }
    }

    void reset() noexcept
    {
        for (auto& channel : data)
            std::fill(channel.begin(), channel.end(), 0.0);
        writeIndex = 0;
    }

    double read(std::size_t channel, double samples) const noexcept
    {
        const auto size = data[channel].size();
        samples = std::clamp(samples, 1.0, static_cast<double>(size - 2));
        double position = static_cast<double>(writeIndex) - samples;
        if (position < 0.0)
            position += static_cast<double>(size);
        const auto first = static_cast<std::size_t>(position);
        const auto second = (first + 1) % size;
        const double fraction = position - static_cast<double>(first);
        return data[channel][first] * (1.0 - fraction) + data[channel][second] * fraction;
    }

    void write(std::size_t channel, double sample) noexcept
    {
        data[channel][writeIndex] = bounded(sample);
    }

    void advance() noexcept { writeIndex = (writeIndex + 1) % data[0].size(); }

private:
    std::array<std::vector<double>, 2> data;
    std::size_t writeIndex = 0;
};

template <typename Derived, typename Parameters>
class Processor
{
public:
    bool prepare(double sampleRate) noexcept
    {
        if (!within(sampleRate, 8000.0, 384000.0)
            || !self().valid(parameters, sampleRate)
            || !self().prepareStorage(sampleRate))
            return false;
        rate = sampleRate;
        prepared = true;
        reset();
        return true;
    }

    bool setParameters(Parameters value) noexcept
    {
        if (!prepared || !self().valid(value, rate))
            return false;
        parameters = value;
        return true;
    }

    Parameters getParameters() const noexcept { return parameters; }
    bool isPrepared() const noexcept { return prepared; }

    void reset() noexcept
    {
        phase = 0.0;
        self().clearState();
    }

    bool processSample(float& left, float& right) noexcept
    {
        if (!prepared || &left == &right)
            return false;
        double l = std::isfinite(left) ? static_cast<double>(left) : 0.0;
        double r = std::isfinite(right) ? static_cast<double>(right) : 0.0;
        self().tick(l, r);
        left = outputSample(l);
        right = outputSample(r);
        phase += self().frequency() / rate;
        phase -= std::floor(phase);
        return true;
    }

    // Both arrays must contain count valid floats. Overlap/null buffers are
    // rejected before any audio/state changes; zero-length calls need no buffers.
    bool process(float* left, float* right, std::size_t count) noexcept
    {
        if (!prepared || !stereoBuffers(left, right, count))
            return false;
        for (std::size_t i = 0; i < count; ++i)
            processSample(left[i], right[i]);
        return true;
    }

protected:
    Parameters parameters {};
    double rate = 0.0, phase = 0.0;

    double oscillator(std::size_t channel, double extraPhase = 0.0) const noexcept
    {
        return std::sin(2.0 * pi * (phase + extraPhase
                           + (channel == 0 ? 0.0 : parameters.stereoPhase)));
    }

    bool prepareStorage(double) noexcept { return true; }
    void clearState() noexcept {}

private:
    Derived& self() noexcept { return static_cast<Derived&>(*this); }
    bool prepared = false;
};

inline bool modulation(double rateHz, double stereoPhase, double minimum, double maximum) noexcept
{
    return within(rateHz, minimum, maximum) && within(stereoPhase, 0.0, 1.0);
}
}

struct ChorusParameters
{
    double rateHz = 0.8;
    double baseDelayMs = 18.0;
    double depthMs = 5.0;
    double mix = 0.5;
    double stereoPhase = 0.25; // Right-channel LFO offset, cycles.
};

// Two independently phased, interpolated wet voices plus dry signal.
class Chorus : public detail::Processor<Chorus, ChorusParameters>
{
    friend class detail::Processor<Chorus, ChorusParameters>;
    bool valid(const ChorusParameters& p, double) const noexcept
    {
        return detail::modulation(p.rateHz, p.stereoPhase, 0.05, 10.0)
            && detail::within(p.baseDelayMs, 5.0, 35.0)
            && detail::within(p.depthMs, 0.0, 15.0) && p.baseDelayMs - p.depthMs >= 1.0
            && detail::within(p.mix, 0.0, 1.0);
    }
    bool prepareStorage(double sampleRate) noexcept { return delay.prepare(sampleRate, 0.060); }
    void clearState() noexcept { delay.reset(); }
    double frequency() const noexcept { return parameters.rateHz; }
    void tick(double& left, double& right) noexcept
    {
        double* channels[] { &left, &right };
        for (std::size_t c = 0; c < 2; ++c)
        {
            double wet = 0.0;
            for (int voice = 0; voice < 2; ++voice)
            {
                const double ms = parameters.baseDelayMs
                    + parameters.depthMs * oscillator(c, 0.25 * voice);
                wet += 0.5 * delay.read(c, ms * rate * 0.001);
            }
            const double dry = *channels[c];
            delay.write(c, dry);
            *channels[c] = detail::blend(dry, wet, parameters.mix);
        }
        delay.advance();
    }
    detail::StereoDelay delay;
};

struct FlangerParameters
{
    double rateHz = 0.25;
    double baseDelayMs = 2.0;
    double depthMs = 1.8;
    double feedback = 0.5;
    double mix = 0.5;
    double stereoPhase = 0.25;
};

// Short swept feed-forward comb with a signed, bounded feedback path.
class Flanger : public detail::Processor<Flanger, FlangerParameters>
{
    friend class detail::Processor<Flanger, FlangerParameters>;
    bool valid(const FlangerParameters& p, double) const noexcept
    {
        return detail::modulation(p.rateHz, p.stereoPhase, 0.01, 10.0)
            && detail::within(p.baseDelayMs, 0.1, 10.0)
            && detail::within(p.depthMs, 0.0, 9.0) && p.baseDelayMs - p.depthMs >= 0.05
            && detail::within(p.feedback, -0.95, 0.95) && detail::within(p.mix, 0.0, 1.0);
    }
    bool prepareStorage(double sampleRate) noexcept { return delay.prepare(sampleRate, 0.025); }
    void clearState() noexcept { delay.reset(); }
    double frequency() const noexcept { return parameters.rateHz; }
    void tick(double& left, double& right) noexcept
    {
        double* channels[] { &left, &right };
        for (std::size_t c = 0; c < 2; ++c)
        {
            const double ms = parameters.baseDelayMs + parameters.depthMs * oscillator(c);
            const double wet = delay.read(c, ms * rate * 0.001);
            const double dry = *channels[c];
            delay.write(c, detail::bounded(dry) + parameters.feedback * wet);
            *channels[c] = detail::blend(dry, wet, parameters.mix);
        }
        delay.advance();
    }
    detail::StereoDelay delay;
};

struct PhaserParameters
{
    double rateHz = 0.4;
    double minimumHz = 200.0;
    double maximumHz = 1600.0;
    double depth = 1.0; // Fraction of the logarithmic frequency sweep.
    double feedback = 0.3;
    double mix = 0.5;
    double stereoPhase = 0.25;
};

// Six first-order all-pass stages: dry/wet cancellation forms three moving
// notches. This is a phase shifter, not another modulated delay.
class Phaser : public detail::Processor<Phaser, PhaserParameters>
{
    friend class detail::Processor<Phaser, PhaserParameters>;
    bool valid(const PhaserParameters& p, double sampleRate) const noexcept
    {
        return detail::modulation(p.rateHz, p.stereoPhase, 0.05, 10.0)
            && detail::within(p.minimumHz, 20.0, sampleRate * 0.45)
            && detail::within(p.maximumHz, 20.0, sampleRate * 0.45)
            && p.minimumHz < p.maximumHz && detail::within(p.depth, 0.0, 1.0)
            && detail::within(p.feedback, -0.9, 0.9) && detail::within(p.mix, 0.0, 1.0);
    }
    void clearState() noexcept { history = {}; previous = {}; }
    double frequency() const noexcept { return parameters.rateHz; }
    void tick(double& left, double& right) noexcept
    {
        double* channels[] { &left, &right };
        const double logMinimum = std::log(parameters.minimumHz);
        const double logRange = std::log(parameters.maximumHz) - logMinimum;
        for (std::size_t c = 0; c < 2; ++c)
        {
            const double hz = std::exp(logMinimum
                + (0.5 + 0.5 * parameters.depth * oscillator(c)) * logRange);
            const double tangent = std::tan(detail::pi * hz / rate);
            const double a = (tangent - 1.0) / (tangent + 1.0);
            const double dry = *channels[c];
            double wet = detail::bounded(detail::bounded(dry) + parameters.feedback * previous[c]);
            for (auto& state : history[c])
            {
                const double output = detail::bounded(a * wet + state);
                state = detail::bounded(wet - a * output);
                wet = output;
            }
            previous[c] = wet;
            *channels[c] = detail::blend(dry, wet, parameters.mix);
        }
    }
    std::array<std::array<double, 6>, 2> history {};
    std::array<double, 2> previous {};
};

struct TremoloParameters
{
    double rateHz = 4.0;
    double depth = 0.7;
    double stereoPhase = 0.25;
};

// Unipolar sine amplitude modulation; depth=0 is unity, depth=1 reaches zero.
class Tremolo : public detail::Processor<Tremolo, TremoloParameters>
{
    friend class detail::Processor<Tremolo, TremoloParameters>;
    bool valid(const TremoloParameters& p, double) const noexcept
    {
        return detail::modulation(p.rateHz, p.stereoPhase, 0.05, 20.0)
            && detail::within(p.depth, 0.0, 1.0);
    }
    double frequency() const noexcept { return parameters.rateHz; }
    void tick(double& left, double& right) noexcept
    {
        left *= 1.0 - parameters.depth * (0.5 + 0.5 * oscillator(0));
        right *= 1.0 - parameters.depth * (0.5 + 0.5 * oscillator(1));
    }
};

struct VibratoParameters
{
    double rateHz = 5.0;
    double baseDelayMs = 8.0;
    double depthMs = 3.0;
    double stereoPhase = 0.25;
};

// 100% wet time-varying delay: pitch modulation, without a chorus dry path.
class Vibrato : public detail::Processor<Vibrato, VibratoParameters>
{
    friend class detail::Processor<Vibrato, VibratoParameters>;
    bool valid(const VibratoParameters& p, double) const noexcept
    {
        return detail::modulation(p.rateHz, p.stereoPhase, 0.05, 12.0)
            && detail::within(p.baseDelayMs, 1.0, 30.0)
            && detail::within(p.depthMs, 0.0, 10.0) && p.baseDelayMs - p.depthMs >= 0.1;
    }
    bool prepareStorage(double sampleRate) noexcept { return delay.prepare(sampleRate, 0.045); }
    void clearState() noexcept { delay.reset(); }
    double frequency() const noexcept { return parameters.rateHz; }
    void tick(double& left, double& right) noexcept
    {
        double* channels[] { &left, &right };
        for (std::size_t c = 0; c < 2; ++c)
        {
            const double ms = parameters.baseDelayMs + parameters.depthMs * oscillator(c);
            const double wet = delay.read(c, ms * rate * 0.001);
            delay.write(c, *channels[c]);
            *channels[c] = wet;
        }
        delay.advance();
    }
    detail::StereoDelay delay;
};

struct RingModulatorParameters
{
    double carrierHz = 100.0;
    double depth = 1.0;
    double stereoPhase = 0.25;
};

// Bipolar sine multiplication creates sum/difference sidebands, unlike tremolo.
class RingModulator : public detail::Processor<RingModulator, RingModulatorParameters>
{
    friend class detail::Processor<RingModulator, RingModulatorParameters>;
    bool valid(const RingModulatorParameters& p, double sampleRate) const noexcept
    {
        return detail::modulation(p.carrierHz, p.stereoPhase, 1.0,
                                  std::min(10000.0, sampleRate * 0.45))
            && detail::within(p.depth, 0.0, 1.0);
    }
    double frequency() const noexcept { return parameters.carrierHz; }
    void tick(double& left, double& right) noexcept
    {
        left *= 1.0 - parameters.depth + parameters.depth * oscillator(0);
        right *= 1.0 - parameters.depth + parameters.depth * oscillator(1);
    }
};
}
