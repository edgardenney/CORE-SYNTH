#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <juce_core/juce_core.h>

namespace coresynth::modulation
{
inline constexpr int lfoCount = 3;
inline constexpr int modEnvelopeCount = 2;

enum class LfoShape { sine, triangle, sawUp, sawDown, square, sampleHold, smoothRandom, count };

inline juce::StringArray lfoShapeNames()
{
    return { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "S&H", "Smooth Random" };
}

inline constexpr std::array<float, 14> lfoSyncBeats {
    0.125f, 1.0f / 6.0f, 0.25f, 0.375f, 1.0f / 3.0f, 0.5f, 0.75f,
    2.0f / 3.0f, 1.0f, 1.5f, 2.0f, 4.0f, 8.0f, 16.0f
};

inline juce::StringArray lfoSyncNames()
{
    return { "1/32", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D",
             "1/4T", "1/4", "1/4D", "1/2", "1 Bar", "2 Bars", "4 Bars" };
}

inline constexpr int defaultLfoSyncIndex = 8;

// LFO 1 keeps its historical parameter ids; LFO 2 and 3 use the lfoN_ prefix.
inline constexpr std::array<const char*, lfoCount> lfoRateIds { "lfo_rate", "lfo2_rate", "lfo3_rate" };
inline constexpr std::array<const char*, lfoCount> lfoShapeIds { "lfo_shape", "lfo2_shape", "lfo3_shape" };
inline constexpr std::array<const char*, lfoCount> lfoSyncIds { "lfo_sync", "lfo2_sync", "lfo3_sync" };
inline constexpr std::array<const char*, lfoCount> lfoDivisionIds {
    "lfo_division", "lfo2_division", "lfo3_division"
};
inline constexpr std::array<const char*, modEnvelopeCount> modEnvelopeAttackIds { "menv1_attack", "menv2_attack" };
inline constexpr std::array<const char*, modEnvelopeCount> modEnvelopeDecayIds { "menv1_decay", "menv2_decay" };
inline constexpr std::array<const char*, modEnvelopeCount> modEnvelopeSustainIds { "menv1_sustain", "menv2_sustain" };
inline constexpr std::array<const char*, modEnvelopeCount> modEnvelopeReleaseIds { "menv1_release", "menv2_release" };

inline float lfoRateHz(float freeRateHz, bool synced, int division, double bpm)
{
    constexpr float minRateHz = 0.001f;
    constexpr float maxRateHz = 20000.0f;

    const auto safeFreeRate = std::isfinite(freeRateHz)
        ? juce::jlimit(minRateHz, maxRateHz, freeRateHz) : 1.0f;

    if (!synced)
        return safeFreeRate;

    const auto index = static_cast<std::size_t>(
        juce::jlimit(0, static_cast<int>(lfoSyncBeats.size()) - 1, division));
    const auto tempo = std::isfinite(bpm) && bpm > 1.0 && bpm <= 1000.0
        ? bpm : 120.0;
    const auto syncedRate = static_cast<float>(tempo / 60.0) / lfoSyncBeats[index];
    return std::isfinite(syncedRate)
        ? juce::jlimit(minRateHz, maxRateHz, syncedRate) : 2.0f;
}

class Lfo
{
public:
    void reset(std::uint32_t seed) noexcept
    {
        phase = 0.0f;
        randomState = seed != 0 ? seed : 0x9E3779B9u;
        previous = nextRandom();
        target = nextRandom();
    }

    float value(LfoShape shape) const noexcept
    {
        switch (shape)
        {
            case LfoShape::triangle: return 1.0f - 4.0f * std::abs(phase - 0.5f);
            case LfoShape::sawUp: return 2.0f * phase - 1.0f;
            case LfoShape::sawDown: return 1.0f - 2.0f * phase;
            case LfoShape::square: return phase < 0.5f ? 1.0f : -1.0f;
            case LfoShape::sampleHold: return previous;
            case LfoShape::smoothRandom:
            {
                const auto blend = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::pi * phase);
                return previous + (target - previous) * blend;
            }
            case LfoShape::sine:
            case LfoShape::count: break;
        }
        return std::sin(juce::MathConstants<float>::twoPi * phase);
    }

    void advance(float rateHz, double sampleRate) noexcept
    {
        // Invalid host timing or parameter values must never poison phase.
        if (!std::isfinite(rateHz) || !std::isfinite(sampleRate)
            || sampleRate < 8000.0 || sampleRate > 384000.0 || rateHz <= 0.0f)
            return;

        // A control oscillator above Nyquist cannot be represented reliably.
        const auto safeRate = juce::jmin(rateHz, static_cast<float>(sampleRate * 0.5));
        phase += safeRate / static_cast<float>(sampleRate);
        if (phase >= 1.0f)
        {
            phase -= std::floor(phase);
            previous = target;
            target = nextRandom();
        }
    }

    float getPhase() const noexcept { return phase; }

private:
    float nextRandom() noexcept
    {
        randomState ^= randomState << 13;
        randomState ^= randomState >> 17;
        randomState ^= randomState << 5;
        return static_cast<float>(randomState) / 2147483648.0f - 1.0f;
    }

    float phase = 0.0f, previous = 0.0f, target = 0.0f;
    std::uint32_t randomState = 0x9E3779B9u;
};

class ModEnvelope
{
public:
    struct Settings { float attack, decay, sustain, release; };

    void noteOn() noexcept { stage = Stage::attack; }
    void noteOff() noexcept
    {
        if (stage != Stage::idle)
        {
            releaseStart = level;
            stage = Stage::release;
        }
    }
    void reset() noexcept { level = 0.0f; stage = Stage::idle; }
    float getValue() const noexcept { return level; }

    float process(const Settings& settings, double sampleRate) noexcept
    {
        const auto rate = static_cast<float>(sampleRate);
        switch (stage)
        {
            case Stage::attack:
                level += 1.0f / juce::jmax(1.0f, settings.attack * rate);
                if (level >= 1.0f)
                {
                    level = 1.0f;
                    stage = Stage::decay;
                }
                break;
            case Stage::decay:
                level -= (1.0f - settings.sustain) / juce::jmax(1.0f, settings.decay * rate);
                if (level <= settings.sustain)
                {
                    level = settings.sustain;
                    stage = Stage::sustain;
                }
                break;
            case Stage::sustain:
                level = settings.sustain;
                break;
            case Stage::release:
                level -= releaseStart / juce::jmax(1.0f, settings.release * rate);
                if (level <= 0.0f)
                {
                    level = 0.0f;
                    stage = Stage::idle;
                }
                break;
            case Stage::idle:
                break;
        }
        return level;
    }

private:
    enum class Stage { idle, attack, decay, sustain, release };
    Stage stage = Stage::idle;
    float level = 0.0f, releaseStart = 0.0f;
};
}
