#pragma once

#include <array>
#include <cmath>
#include <juce_core/juce_core.h>

// HALO-16: a circular sixteen-stage function generator. Each stage has its own
// time and level; the voice walks the ring from stage 1, optionally slewing
// between levels, and loops back to the LOOP stage. Its CV drives pitch
// (quantised), filter cutoff and a VCA directly from the MODULAR page.
namespace coresynth::modulation
{
inline constexpr int haloStageCount = 16;

inline juce::String haloTimeId(int stage) { return "halo_t" + juce::String(stage + 1); }
inline juce::String haloLevelId(int stage) { return "halo_v" + juce::String(stage + 1); }

inline juce::StringArray haloParameterIds()
{
    juce::StringArray ids;
    for (int i = 0; i < haloStageCount; ++i)
        ids.add(haloTimeId(i));
    for (int i = 0; i < haloStageCount; ++i)
        ids.add(haloLevelId(i));
    ids.addArray({ "halo_range", "halo_mult", "halo_stages", "halo_loop", "halo_mode",
                   "halo_slew", "halo_quantise", "halo_pitch", "halo_cutoff", "halo_amp" });
    return ids;
}

inline juce::StringArray haloRangeNames() { return { "Fast", "Medium", "Slow", "Sync" }; }
inline juce::StringArray haloModeNames() { return { "Loop", "Once", "Sustain" }; }
inline juce::StringArray haloQuantiseNames() { return { "Free", "Chromatic", "Major", "Minor", "Pentatonic" }; }

inline float haloDefaultLevel(int stage)
{
    static constexpr float pattern[haloStageCount] {
        0.0f, 0.58f, 0.29f, 0.71f, 0.42f, 1.0f, 0.58f, 0.25f,
        0.0f, 0.42f, 0.83f, 0.29f, 0.58f, 0.17f, 0.71f, 0.42f
    };
    return pattern[juce::jlimit(0, haloStageCount - 1, stage)];
}

inline float haloQuantise(float semitones, int scale)
{
    if (scale <= 0)
        return semitones;
    if (scale == 1)
        return std::round(semitones);
    static constexpr int major[] { 0, 2, 4, 5, 7, 9, 11 };
    static constexpr int minor[] { 0, 2, 3, 5, 7, 8, 10 };
    static constexpr int pentatonic[] { 0, 3, 5, 7, 10 };
    const int* degrees = scale == 2 ? major : scale == 3 ? minor : pentatonic;
    const int count = scale == 4 ? 5 : 7;
    const auto octave = std::floor(semitones / 12.0f);
    const auto within = semitones - octave * 12.0f;
    float best = 0.0f, bestDistance = 100.0f;
    for (int i = 0; i <= count; ++i)
    {
        const auto candidate = i == count ? 12.0f : static_cast<float>(degrees[i]);
        const auto distance = std::abs(candidate - within);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = candidate;
        }
    }
    return octave * 12.0f + best;
}

class HaloSequencer
{
public:
    struct Settings
    {
        std::array<float, haloStageCount> times {}, levels {};
        int range = 1, stages = haloStageCount, loopStage = 1, mode = 0;
        float multiplier = 1.0f, slew = 0.0f;
        double bpm = 120.0;
    };

    static float stageSeconds(const Settings& settings, int stage)
    {
        const auto t = juce::jlimit(0.0f, 1.0f, settings.times[static_cast<std::size_t>(stage)]);
        if (settings.range == 3)
        {
            static constexpr float beats[] { 0.125f, 0.25f, 0.5f, 1.0f, 2.0f };
            const auto index = juce::jlimit(0, 4, static_cast<int>(std::round(t * 4.0f)));
            const auto tempo = settings.bpm > 1.0 ? settings.bpm : 120.0;
            return static_cast<float>(60.0 / tempo) * beats[index] * settings.multiplier;
        }
        static constexpr float minimum[] { 0.01f, 0.08f, 0.6f };
        static constexpr float maximum[] { 1.0f, 8.0f, 60.0f };
        const auto range = static_cast<std::size_t>(juce::jlimit(0, 2, settings.range));
        return minimum[range] * std::pow(maximum[range] / minimum[range], t) * settings.multiplier;
    }

    void noteOn(const Settings& settings) noexcept
    {
        stage = 0;
        elapsed = 0.0f;
        finished = false;
        gate = true;
        previous = settings.levels[0];
        output = previous;
        pulse = true;
    }

    void noteOff() noexcept { gate = false; }

    void reset() noexcept
    {
        stage = 0;
        elapsed = 0.0f;
        output = previous = 0.0f;
        finished = false;
        gate = false;
        pulse = false;
    }

    float process(const Settings& settings, double sampleRate) noexcept
    {
        pulse = false;
        const auto last = juce::jlimit(0, haloStageCount - 1, settings.stages - 1);
        if (stage > last)
            stage = last;
        if (!finished)
        {
            elapsed += 1.0f / static_cast<float>(sampleRate);
            const auto duration = juce::jmax(0.001f, stageSeconds(settings, stage));
            if (elapsed >= duration)
            {
                elapsed -= duration;
                previous = output;
                if (stage < last)
                    ++stage;
                else if (settings.mode == 0 || (settings.mode == 2 && gate))
                    stage = juce::jlimit(0, last, settings.loopStage - 1);
                else
                    finished = true;
                pulse = !finished;
            }
        }
        const auto target = settings.levels[static_cast<std::size_t>(stage)];
        if (settings.slew <= 0.0001f || finished)
            output = target;
        else
        {
            const auto duration = juce::jmax(0.001f, stageSeconds(settings, stage));
            const auto fraction = juce::jlimit(0.0f, 1.0f, elapsed / (duration * settings.slew));
            const auto eased = fraction * fraction * (3.0f - 2.0f * fraction);
            output = previous + (target - previous) * eased;
        }
        return output;
    }

    float getValue() const noexcept { return output; }
    int getStage() const noexcept { return stage; }
    bool stagePulse() const noexcept { return pulse; }

private:
    int stage = 0;
    float elapsed = 0.0f, previous = 0.0f, output = 0.0f;
    bool finished = false, gate = false, pulse = false;
};
}
