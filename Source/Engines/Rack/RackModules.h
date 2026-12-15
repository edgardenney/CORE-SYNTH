#pragma once

#include "../Analog/AnalogOscillator.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

// Per-voice sound sources and processors for the third row of the main rack.
namespace coresynth::rack
{
constexpr float twoPi = 6.28318530717958647692f;

inline float wrapPhase(float phase) noexcept
{
    phase -= std::floor(phase);
    return phase >= 1.0f ? 0.0f : phase;
}

// Two band-limited oscillators. B sits a musical interval away from A, can be
// detuned against it, and can phase-modulate A for metallic or vocal timbres.
// SHAPE morphs both from sine through saw to square.
class DualOscillator
{
public:
    struct Settings
    {
        float interval = 7.0f;  // semitones, B relative to A
        float detune = 0.0f;    // 0..1, up to +/-25 cents spread
        float shape = 0.5f;     // 0 sine, 0.5 saw, 1 square
        float fm = 0.0f;        // 0..1 phase-modulation index of B into A
    };

    void reset(float startPhaseA = 0.0f, float startPhaseB = 0.25f) noexcept
    {
        phaseA = wrapPhase(startPhaseA);
        phaseB = wrapPhase(startPhaseB);
    }

    float render(float frequency, float sampleRate, const Settings& s) noexcept
    {
        const auto cents = s.detune * 25.0f;
        const auto frequencyA = frequency * std::pow(2.0f, -cents / 1200.0f);
        const auto frequencyB = frequency * std::pow(2.0f, (s.interval * 100.0f + cents) / 1200.0f);
        const auto incrementA = std::clamp(frequencyA / sampleRate, 0.0f, 0.45f);
        const auto incrementB = std::clamp(frequencyB / sampleRate, 0.0f, 0.45f);

        const auto b = shaped(phaseB, incrementB, s.shape);
        // Phase modulation keeps the pitch stable while the spectrum brightens.
        const auto modulatedPhase = wrapPhase(phaseA + s.fm * 0.45f * std::sin(twoPi * phaseB));
        const auto a = shaped(modulatedPhase, incrementA, s.shape);
        phaseA = wrapPhase(phaseA + incrementA);
        phaseB = wrapPhase(phaseB + incrementB);
        return 0.5f * (a + b);
    }

private:
    static float shaped(float phase, float increment, float shape) noexcept
    {
        if (shape <= 0.5f)
        {
            const auto t = std::clamp(shape * 2.0f, 0.0f, 1.0f);
            return (1.0f - t) * std::sin(twoPi * phase) + t * analog::renderWaveform(1, phase, increment, 0.5f);
        }
        const auto t = std::clamp((shape - 0.5f) * 2.0f, 0.0f, 1.0f);
        return (1.0f - t) * analog::renderWaveform(1, phase, increment, 0.5f)
             + t * analog::renderWaveform(2, phase, increment, 0.5f);
    }

    float phaseA = 0.0f;
    float phaseB = 0.25f;
};

// Seven detuned band-limited saws spread across the stereo field.
class SwarmOscillator
{
public:
    static constexpr int voices = 7;

    struct Settings
    {
        float detune = 0.35f;  // 0..1, up to +/-60 cents at the outer voices
        float spread = 0.7f;   // 0..1 stereo width
        int octave = 0;        // -2..2
    };

    struct Output
    {
        float left = 0.0f;
        float right = 0.0f;
    };

    void reset(std::uint32_t seed) noexcept
    {
        for (auto& phase : phases)
        {
            seed = seed * 1664525u + 1013904223u;
            phase = static_cast<float>(seed >> 8) / 16777216.0f;
        }
    }

    Output render(float frequency, float sampleRate, const Settings& s) noexcept
    {
        Output out;
        const auto base = frequency * std::pow(2.0f, static_cast<float>(std::clamp(s.octave, -2, 2)));
        for (int i = 0; i < voices; ++i)
        {
            // Offsets run -1..1 on a slightly uneven curve so the beating never locks.
            const auto offset = static_cast<float>(i - voices / 2) / static_cast<float>(voices / 2);
            const auto curved = offset * (0.55f + 0.45f * std::abs(offset));
            const auto voiceFrequency = base * std::pow(2.0f, curved * s.detune * 60.0f / 1200.0f);
            const auto increment = std::clamp(voiceFrequency / sampleRate, 0.0f, 0.45f);
            auto& phase = phases[static_cast<std::size_t>(i)];
            const auto value = analog::renderWaveform(1, phase, increment, 0.5f);
            phase = wrapPhase(phase + increment);
            const auto pan = std::clamp(offset * s.spread, -1.0f, 1.0f);
            out.left += value * std::sqrt(0.5f * (1.0f - pan));
            out.right += value * std::sqrt(0.5f * (1.0f + pan));
        }
        const auto gain = 1.0f / std::sqrt(static_cast<float>(voices));
        out.left *= gain;
        out.right *= gain;
        return out;
    }

private:
    std::array<float, voices> phases {};
};

// Two resonant peaks added in parallel to the signal, like a formant bank.
class DualPeakFilter
{
public:
    struct Settings
    {
        float frequencyA = 500.0f;
        float frequencyB = 2000.0f;
        float resonance = 4.0f;  // Q of both peaks
        float mix = 0.0f;        // 0..1 amount of peak boost
    };

    void reset() noexcept { state = {}; }

    // Coefficients depend only on block-rate settings, so compute them once per block.
    void prepare(const Settings& s, float sampleRate) noexcept
    {
        settings = s;
        const auto nyquistSafe = sampleRate * 0.45f;
        for (std::size_t p = 0; p < 2; ++p)
        {
            const auto frequency = std::clamp(p == 0 ? s.frequencyA : s.frequencyB, 20.0f, nyquistSafe);
            const auto g = std::tan(3.14159265358979f * frequency / sampleRate);
            const auto k = 1.0f / std::clamp(s.resonance, 0.5f, 20.0f);
            auto& c = coefficients[p];
            c.g = g;
            c.k = k;
            c.a1 = 1.0f / (1.0f + g * (g + k));
        }
    }

    float process(int channel, float input) noexcept
    {
        if (settings.mix <= 0.0f)
            return input;
        float peaks = 0.0f;
        for (std::size_t p = 0; p < 2; ++p)
        {
            const auto& c = coefficients[p];
            auto& st = state[static_cast<std::size_t>(std::clamp(channel, 0, 1))][p];
            const auto v1 = c.a1 * (st.ic1 + c.g * (input - st.ic2));
            const auto v2 = st.ic2 + c.g * v1;
            st.ic1 = 2.0f * v1 - st.ic1;
            st.ic2 = 2.0f * v2 - st.ic2;
            peaks += v1 * c.k;  // unity gain at the centre frequency
        }
        return input + settings.mix * 2.0f * peaks;
    }

private:
    struct Coefficients { float g = 0.0f, k = 1.0f, a1 = 1.0f; };
    struct State { float ic1 = 0.0f, ic2 = 0.0f; };
    Settings settings;
    std::array<Coefficients, 2> coefficients {};
    std::array<std::array<State, 2>, 2> state {};
};
}
