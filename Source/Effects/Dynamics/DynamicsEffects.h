#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace coresynth::effects::dynamics
{
// In-place stereo cores, with no allocations or locks. The owner must serialize
// prepare, reset, configuration and processing. Buffers must not overlap.
// Non-finite samples become zero; all inputs/outputs are bounded to +/- 1e6.
// Configuration is rejected atomically when non-finite or out of range.
// Rates are 8-384 kHz, times are milliseconds, levels are dBFS.
namespace detail
{
constexpr double limit = 1000000.0;
inline bool range(double x, double lo, double hi) noexcept
{ return std::isfinite(x) && x >= lo && x <= hi; }
inline double clean(double x) noexcept
{ return std::isfinite(x) ? std::clamp(x, -limit, limit) : 0.0; }
inline double coefficient(double ms, double rate) noexcept
{ return ms <= 0.0 ? 0.0 : std::exp(-1.0 / (0.001 * ms * rate)); }
inline double dbToGain(double db) noexcept { return std::pow(10.0, db / 20.0); }
inline double gainToDb(double gain) noexcept { return 20.0 * std::log10(std::max(gain, 1.0e-12)); }
inline double follow(double old, double value, double attack, double release) noexcept
{ const auto c = value > old ? attack : release; return value + c * (old - value); }
inline bool validBuffers(float* l, float* r, std::size_t n) noexcept
{ return n == 0 || (l != nullptr && r != nullptr && l != r); }
inline bool validRate(double rate) noexcept { return range(rate, 8000.0, 384000.0); }
inline float out(double x) noexcept { return static_cast<float>(clean(x)); }

struct Envelope
{
    double value = 0.0;
    double tick(double input, double attack, double release) noexcept
    { value = follow(value, input, attack, release); return value; }
};
}

struct CompressorParameters
{
    float thresholdDb = 0.0f; // [-120, 0]
    float ratio = 1.0f;       // [1, 100]
    float attackMs = 10.0f;   // [0, 1000]
    float releaseMs = 100.0f; // [0, 5000]
    float makeupDb = 0.0f;    // [-24, 24]
};
inline bool valid(const CompressorParameters& p) noexcept
{
    return detail::range(p.thresholdDb, -120, 0) && detail::range(p.ratio, 1, 100)
        && detail::range(p.attackMs, 0, 1000) && detail::range(p.releaseMs, 0, 5000)
        && detail::range(p.makeupDb, -24, 24);
}

// Peak detector, hard knee, shared maximum-channel detector. No lookahead.
class Compressor
{
public:
    bool prepare(double sampleRate) noexcept
    { prepared = detail::validRate(sampleRate); if (prepared) { rate = sampleRate; update(); reset(); } return prepared; }
    void reset() noexcept { envelope = {}; }
    bool setParameters(const CompressorParameters& value) noexcept
    { if (!valid(value)) return false; params = value; update(); return true; }
    CompressorParameters getParameters() const noexcept { return params; }
    bool process(float* left, float* right, std::size_t count) noexcept
    {
        if (!prepared || !detail::validBuffers(left, right, count)) return false;
        for (std::size_t i = 0; i < count; ++i)
        {
            double l = detail::clean(left[i]), r = detail::clean(right[i]);
            const double level = envelope.tick(std::max(std::abs(l), std::abs(r)), attack, release);
            const double over = std::max(0.0, detail::gainToDb(level) - params.thresholdDb);
            const double gain = detail::dbToGain(params.makeupDb - over * (1.0 - 1.0 / params.ratio));
            left[i] = detail::out(l * gain); right[i] = detail::out(r * gain);
        }
        return true;
    }
private:
    void update() noexcept { attack = detail::coefficient(params.attackMs, rate); release = detail::coefficient(params.releaseMs, rate); }
    CompressorParameters params {};
    detail::Envelope envelope {};
    double rate = 48000, attack = 0, release = 0;
    bool prepared = false;
};

struct LimiterParameters
{
    float ceilingDb = 0.0f; // [-60, 0]
    float releaseMs = 100.0f; // [0, 5000]
};
// Instantaneous linked peak limiting with a release envelope and hard ceiling.
// Sample peak only: no lookahead, oversampling or intersample-peak guarantee.
class Limiter
{
public:
    bool prepare(double sampleRate) noexcept
    { prepared = detail::validRate(sampleRate); if (prepared) { rate = sampleRate; update(); reset(); } return prepared; }
    void reset() noexcept { gain = 1.0; }
    bool setParameters(LimiterParameters p) noexcept
    { if (!detail::range(p.ceilingDb, -60, 0) || !detail::range(p.releaseMs, 0, 5000)) return false; params = p; update(); return true; }
    LimiterParameters getParameters() const noexcept { return params; }
    bool process(float* left, float* right, std::size_t count) noexcept
    {
        if (!prepared || !detail::validBuffers(left, right, count)) return false;
        for (std::size_t i = 0; i < count; ++i)
        {
            const double l = detail::clean(left[i]), r = detail::clean(right[i]);
            const double peak = std::max(std::abs(l), std::abs(r));
            const double target = peak > ceiling ? ceiling / peak : 1.0;
            gain = target < gain ? target : target + release * (gain - target);
            left[i] = detail::out(std::clamp(l * gain, -ceiling, ceiling));
            right[i] = detail::out(std::clamp(r * gain, -ceiling, ceiling));
        }
        return true;
    }
private:
    void update() noexcept { ceiling = detail::dbToGain(params.ceilingDb); release = detail::coefficient(params.releaseMs, rate); }
    LimiterParameters params {};
    double rate = 48000, ceiling = 1, release = 0, gain = 1;
    bool prepared = false;
};

struct GateParameters
{
    float thresholdDb = -60.0f; // [-120, 0]
    float rangeDb = 0.0f;       // [0, 120], attenuation when closed
    float attackMs = 5.0f;      // [0, 1000]
    float releaseMs = 100.0f;   // [0, 5000]
};
// Linked peak detector with smoothed gain; no hysteresis or hold.
class Gate
{
public:
    bool prepare(double sampleRate) noexcept
    { prepared = detail::validRate(sampleRate); if (prepared) { rate = sampleRate; update(); reset(); } return prepared; }
    void reset() noexcept { gain = 1.0; }
    bool setParameters(GateParameters p) noexcept
    {
        if (!detail::range(p.thresholdDb, -120, 0) || !detail::range(p.rangeDb, 0, 120)
            || !detail::range(p.attackMs, 0, 1000) || !detail::range(p.releaseMs, 0, 5000)) return false;
        params = p; update(); return true;
    }
    GateParameters getParameters() const noexcept { return params; }
    bool process(float* left, float* right, std::size_t count) noexcept
    {
        if (!prepared || !detail::validBuffers(left, right, count)) return false;
        for (std::size_t i = 0; i < count; ++i)
        {
            const double l = detail::clean(left[i]), r = detail::clean(right[i]);
            const double target = std::max(std::abs(l), std::abs(r)) >= threshold ? 1.0 : floor;
            gain = detail::follow(gain, target, attack, release);
            left[i] = detail::out(l * gain); right[i] = detail::out(r * gain);
        }
        return true;
    }
private:
    void update() noexcept { threshold = detail::dbToGain(params.thresholdDb); floor = detail::dbToGain(-params.rangeDb); attack = detail::coefficient(params.attackMs, rate); release = detail::coefficient(params.releaseMs, rate); }
    GateParameters params {};
    double rate = 48000, threshold = 0.001, floor = 1, attack = 0, release = 0, gain = 1;
    bool prepared = false;
};

struct TransientParameters
{
    float attackDb = 0.0f; // [-24, 24]
    float sustainDb = 0.0f; // [-24, 24]
    float fastMs = 2.0f;    // [0.1, 100]
    float slowMs = 80.0f;   // [1, 1000], strictly greater than fastMs
};
// Linked fast/slow peak envelopes estimate transients; this is not lookahead.
class TransientShaper
{
public:
    bool prepare(double sampleRate) noexcept
    { prepared = detail::validRate(sampleRate); if (prepared) { rate = sampleRate; update(); reset(); } return prepared; }
    void reset() noexcept { fast = {}; slow = {}; }
    bool setParameters(TransientParameters p) noexcept
    {
        if (!detail::range(p.attackDb, -24, 24) || !detail::range(p.sustainDb, -24, 24)
            || !detail::range(p.fastMs, 0.1, 100) || !detail::range(p.slowMs, 1, 1000) || p.slowMs <= p.fastMs) return false;
        params = p; update(); return true;
    }
    TransientParameters getParameters() const noexcept { return params; }
    bool process(float* left, float* right, std::size_t count) noexcept
    {
        if (!prepared || !detail::validBuffers(left, right, count)) return false;
        for (std::size_t i = 0; i < count; ++i)
        {
            const double l = detail::clean(left[i]), r = detail::clean(right[i]);
            const double peak = std::max(std::abs(l), std::abs(r));
            const double f = fast.tick(peak, fastCoeff, fastCoeff);
            const double s = slow.tick(peak, slowCoeff, slowCoeff);
            const double transient = std::clamp((f - s) / std::max(f, 1.0e-12), 0.0, 1.0);
            const double gain = detail::dbToGain(params.attackDb * transient + params.sustainDb * (1.0 - transient));
            left[i] = detail::out(l * gain); right[i] = detail::out(r * gain);
        }
        return true;
    }
private:
    void update() noexcept { fastCoeff = detail::coefficient(params.fastMs, rate); slowCoeff = detail::coefficient(params.slowMs, rate); }
    TransientParameters params {};
    detail::Envelope fast {}, slow {};
    double rate = 48000, fastCoeff = 0, slowCoeff = 0;
    bool prepared = false;
};

struct ClipperParameters
{
    float ceiling = 1.0f; // linear [0.001, 1]
    float drive = 1.0f;   // linear [1, 100]
};
// Hard symmetric sample clipper; not oversampled and may alias.
class Clipper
{
public:
    bool prepare(double sampleRate) noexcept { prepared = detail::validRate(sampleRate); return prepared; }
    void reset() noexcept {}
    bool setParameters(ClipperParameters p) noexcept
    { if (!detail::range(p.ceiling, 0.001, 1) || !detail::range(p.drive, 1, 100)) return false; params = p; return true; }
    ClipperParameters getParameters() const noexcept { return params; }
    bool process(float* left, float* right, std::size_t count) noexcept
    {
        if (!prepared || !detail::validBuffers(left, right, count)) return false;
        for (std::size_t i = 0; i < count; ++i)
        {
            left[i] = static_cast<float>(std::clamp(detail::clean(left[i]) * params.drive, -double(params.ceiling), double(params.ceiling)));
            right[i] = static_cast<float>(std::clamp(detail::clean(right[i]) * params.drive, -double(params.ceiling), double(params.ceiling)));
        }
        return true;
    }
private:
    ClipperParameters params {};
    bool prepared = false;
};

struct MultibandParameters
{
    float lowCrossoverHz = 200.0f;
    float highCrossoverHz = 2000.0f;
    std::array<CompressorParameters, 3> bands {};
};
// Complementary first-order low/mid/high split. Band gains have independent
// linked peak detectors. Unity gains reconstruct the input; crossover slopes
// are gentle and are not phase-linear/brick-wall or Linkwitz-Riley filters.
class MultibandCompressor
{
public:
    bool prepare(double sampleRate) noexcept
    {
        prepared = false;
        if (!detail::validRate(sampleRate) || !validForRate(params, sampleRate)) return false;
        rate = sampleRate; update(); reset(); prepared = true; return true;
    }
    void reset() noexcept { low = {}; high = {}; envelopes = {}; }
    bool setParameters(const MultibandParameters& p) noexcept
    {
        if (!validForRate(p, rate)) return false;
        params = p; update(); return true;
    }
    MultibandParameters getParameters() const noexcept { return params; }
    bool process(float* left, float* right, std::size_t count) noexcept
    {
        if (!prepared || !detail::validBuffers(left, right, count)) return false;
        for (std::size_t i = 0; i < count; ++i)
        {
            const std::array<double, 2> input { detail::clean(left[i]), detail::clean(right[i]) };
            std::array<std::array<double, 2>, 3> bands {};
            for (std::size_t c = 0; c < 2; ++c)
            {
                low[c] += lowCoeff * (input[c] - low[c]);
                high[c] += highCoeff * (input[c] - high[c]);
                bands[0][c] = low[c]; bands[1][c] = high[c] - low[c]; bands[2][c] = input[c] - high[c];
            }
            std::array<double, 2> output {};
            for (std::size_t b = 0; b < 3; ++b)
            {
                const auto& p = params.bands[b];
                const double peak = std::max(std::abs(bands[b][0]), std::abs(bands[b][1]));
                const double level = envelopes[b].tick(peak, attack[b], release[b]);
                const double over = std::max(0.0, detail::gainToDb(level) - p.thresholdDb);
                const double gain = detail::dbToGain(p.makeupDb - over * (1.0 - 1.0 / p.ratio));
                output[0] += bands[b][0] * gain; output[1] += bands[b][1] * gain;
            }
            left[i] = detail::out(output[0]); right[i] = detail::out(output[1]);
        }
        return true;
    }
private:
    static bool validForRate(const MultibandParameters& p, double r) noexcept
    {
        if (!detail::range(p.lowCrossoverHz, 20, r * 0.49)
            || !detail::range(p.highCrossoverHz, 20, r * 0.49)
            || p.lowCrossoverHz >= p.highCrossoverHz) return false;
        for (const auto& band : p.bands) if (!valid(band)) return false;
        return true;
    }
    void update() noexcept
    {
        constexpr double twoPi = 6.2831853071795864769;
        lowCoeff = -std::expm1(-twoPi * params.lowCrossoverHz / rate);
        highCoeff = -std::expm1(-twoPi * params.highCrossoverHz / rate);
        for (std::size_t i = 0; i < 3; ++i)
        { attack[i] = detail::coefficient(params.bands[i].attackMs, rate); release[i] = detail::coefficient(params.bands[i].releaseMs, rate); }
    }
    MultibandParameters params {};
    std::array<double, 2> low {}, high {};
    std::array<detail::Envelope, 3> envelopes {};
    std::array<double, 3> attack {}, release {};
    double rate = 48000, lowCoeff = 0, highCoeff = 0;
    bool prepared = false;
};
} // namespace coresynth::effects::dynamics
