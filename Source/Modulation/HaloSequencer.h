#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <juce_core/juce_core.h>

// HALO-16 is a 16-stage CV and performance sequencer. It supports forward,
// reverse, ping-pong and random traversal, swing, probability and ratchets.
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
                   "halo_slew", "halo_quantise", "halo_pitch", "halo_cutoff", "halo_amp",
                   "halo_direction", "halo_swing", "halo_ratchet", "halo_probability" });
    return ids;
}

inline juce::StringArray haloRangeNames() { return { "Fast", "Medium", "Slow", "Sync" }; }
inline juce::StringArray haloModeNames() { return { "Loop", "Once", "Sustain" }; }
inline juce::StringArray haloQuantiseNames() { return { "Free", "Chromatic", "Major", "Minor", "Pentatonic" }; }
inline juce::StringArray haloDirectionNames() { return { "Forward", "Reverse", "Ping-Pong", "Random" }; }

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
        int direction = 0, ratchet = 1;
        float multiplier = 1.0f, slew = 0.0f, swing = 0.0f, probability = 1.0f;
        double bpm = 120.0;
    };

    static float stageSeconds(const Settings& settings, int stage)
    {
        const auto index = static_cast<std::size_t>(juce::jlimit(0, haloStageCount - 1, stage));
        const auto t = juce::jlimit(0.0f, 1.0f, settings.times[index]);
        if (settings.range == 3)
        {
            static constexpr float beats[] { 0.125f, 0.25f, 0.5f, 1.0f, 2.0f };
            const auto beatIndex = juce::jlimit(0, 4, static_cast<int>(std::round(t * 4.0f)));
            const auto tempo = std::isfinite(settings.bpm) && settings.bpm > 1.0 ? settings.bpm : 120.0;
            return static_cast<float>(60.0 / tempo) * beats[beatIndex]
                 * juce::jlimit(0.01f, 8.0f, settings.multiplier);
        }
        static constexpr float minimum[] { 0.01f, 0.08f, 0.6f };
        static constexpr float maximum[] { 1.0f, 8.0f, 60.0f };
        const auto rangeIndex = static_cast<std::size_t>(juce::jlimit(0, 2, settings.range));
        return minimum[rangeIndex] * std::pow(maximum[rangeIndex] / minimum[rangeIndex], t)
             * juce::jlimit(0.01f, 8.0f, settings.multiplier);
    }

    static float stageDurationSeconds(const Settings& settings, int stage)
    {
        const auto base = stageSeconds(settings, stage);
        const auto amount = juce::jlimit(0.0f, 0.49f, settings.swing);
        return base * ((stage & 1) == 0 ? 1.0f + amount : 1.0f - amount);
    }

    void noteOn(const Settings& settings) noexcept
    {
        const auto last = juce::jlimit(0, haloStageCount - 1, settings.stages - 1);
        direction = juce::jlimit(0, 3, settings.direction);
        travelDirection = 1;
        stage = direction == 1 ? last : 0;
        elapsed = 0.0f;
        stepsPlayed = 0;
        nextRatchet = 1;
        finished = false;
        gate = true;
        previous = output = 0.0f;
        triggerStage(settings);
        previous = output = stageActive ? safeLevel(settings, stage) : 0.0f;
        pulse = stageActive;
    }

    void noteOff() noexcept { gate = false; }

    void reset() noexcept
    {
        stage = 0;
        elapsed = 0.0f;
        output = previous = 0.0f;
        stepsPlayed = 0;
        nextRatchet = 1;
        travelDirection = 1;
        direction = 0;
        finished = false;
        gate = false;
        pulse = false;
        stageActive = false;
        randomState = 0x9E3779B9u;
    }

    float process(const Settings& settings, double sampleRate) noexcept
    {
        pulse = false;
        if (!std::isfinite(sampleRate) || sampleRate <= 0.0)
            return output;

        const auto last = juce::jlimit(0, haloStageCount - 1, settings.stages - 1);
        stage = juce::jlimit(0, last, stage);
        if (!finished)
        {
            const auto duration = juce::jmax(0.001f, stageDurationSeconds(settings, stage));
            elapsed += 1.0f / static_cast<float>(sampleRate);
            const auto ratchets = juce::jlimit(1, 8, settings.ratchet);
            const auto interval = duration / static_cast<float>(ratchets);
            if (nextRatchet <= ratchets && elapsed >= interval * static_cast<float>(nextRatchet))
            {
                pulse = stageActive;
                ++nextRatchet;
            }
            if (elapsed >= duration)
            {
                elapsed -= duration;
                previous = output;
                advanceStage(settings, last);
                if (!finished)
                    triggerStage(settings);
                nextRatchet = 1;
            }
        }

        const auto target = stageActive ? safeLevel(settings, stage) : 0.0f;
        if (settings.slew <= 0.0001f || finished)
            output = target;
        else
        {
            const auto duration = juce::jmax(0.001f, stageDurationSeconds(settings, stage));
            const auto fraction = juce::jlimit(0.0f, 1.0f,
                elapsed / (duration * juce::jlimit(0.0f, 1.0f, settings.slew)));
            const auto eased = fraction * fraction * (3.0f - 2.0f * fraction);
            output = previous + (target - previous) * eased;
        }
        return output;
    }

    float getValue() const noexcept { return output; }
    int getStage() const noexcept { return stage; }
    bool stagePulse() const noexcept { return pulse; }

private:
    static float safeLevel(const Settings& settings, int index) noexcept
    {
        return juce::jlimit(0.0f, 1.0f, settings.levels[static_cast<std::size_t>(index)]);
    }

    std::uint32_t nextRandom() noexcept
    {
        randomState ^= randomState << 13;
        randomState ^= randomState >> 17;
        randomState ^= randomState << 5;
        return randomState;
    }

    float randomUnit() noexcept
    {
        return static_cast<float>(nextRandom()) / 4294967295.0f;
    }

    void triggerStage(const Settings& settings) noexcept
    {
        const auto chance = juce::jlimit(0.0f, 1.0f, settings.probability);
        stageActive = chance >= 1.0f || (chance > 0.0f && randomUnit() < chance);
    }

    void advanceStage(const Settings& settings, int last) noexcept
    {
        ++stepsPlayed;
        const auto loopMode = settings.mode == 0 || (settings.mode == 2 && gate);
        if (settings.mode == 1 && stepsPlayed >= juce::jmax(1, settings.stages))
        {
            finished = true;
            return;
        }

        switch (direction)
        {
            case 1: // Reverse: loop between the selected loop point and the final stage.
            {
                const auto lower = juce::jlimit(0, last, settings.loopStage - 1);
                if (stage > lower)
                    --stage;
                else if (loopMode)
                    stage = last;
                else
                    finished = true;
                break;
            }
            case 2: // Ping-pong.
                if (last == 0)
                {
                    if (loopMode)
                        stage = 0;
                    else
                        finished = true;
                }
                else if (travelDirection > 0 && stage >= last)
                {
                    if (loopMode)
                    {
                        travelDirection = -1;
                        stage = last - 1;
                    }
                    else
                        finished = true;
                }
                else if (travelDirection < 0 && stage <= 0)
                {
                    if (loopMode)
                    {
                        travelDirection = 1;
                        stage = 1;
                    }
                    else
                        finished = true;
                }
                else
                    stage += travelDirection;
                break;
            case 3: // Random stage order.
                if (loopMode || settings.mode == 1)
                    stage = static_cast<int>(nextRandom() % static_cast<std::uint32_t>(last + 1));
                else
                    finished = true;
                break;
            default: // Forward.
                if (stage < last)
                    ++stage;
                else if (loopMode)
                    stage = juce::jlimit(0, last, settings.loopStage - 1);
                else
                    finished = true;
                break;
        }
    }

    int stage = 0;
    int direction = 0, travelDirection = 1, stepsPlayed = 0, nextRatchet = 1;
    float elapsed = 0.0f, previous = 0.0f, output = 0.0f;
    std::uint32_t randomState = 0x9E3779B9u;
    bool finished = false, gate = false, pulse = false, stageActive = false;
};
}
